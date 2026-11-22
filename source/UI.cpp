#include "UI.h"

#include "SKSEMenuFramework.h"

#include "MiniMap.h"
#include "PreciseSlider.h"
#include "Settings.h"

#include "utils/Logger.h"
#include "utils/Strings.h"
#include "utils/Toggle.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace UI
{
	namespace
	{
		std::string statusMessage;

		// The slider the arrow keys currently drive. Set by clicking one.
		std::string selectedSlider;

		// The display values (corner, that corner's offsets, the scale after the runtime cap) the page last handed to
		// ApplyDisplaySettings. A widget that reports a change queues an apply only when one of them really differs, so
		// a slider that says "changed" every frame with the same value can never re-apply the minimap at frame rate
		// (test d844: typed Scale over the cap, ~90 applies a second, Skyrim died in Scaleform). Reset whenever the
		// settings are applied from somewhere else (Reload / Restore defaults), so going back to an earlier value is
		// never mistaken for "already applied".
		struct AppliedDisplay
		{
			bool valid = false;
			std::uint32_t anchor = 0;
			float offsetX = 0.0F;
			float offsetY = 0.0F;
			float scale = 0.0F;
		};
		AppliedDisplay lastQueuedDisplay;

		// Which key, if any, the next keypress should be bound to. kNone means the Bind
		// buttons are idle; OnInputEvent clears it back to kNone as soon as it captures one.
		enum class BindTarget
		{
			kNone,
			kHide,
			kZoom
		};
		std::atomic<BindTarget> bindTarget{ BindTarget::kNone };
		SKSEMenuFramework::Model::InputEvent* inputHook = nullptr;

		// Every list of drawn options is a parallel key/label pair: the key array names the
		// translation key, the label array holds the compiled English fallback. ComboTR() below
		// pairs them by index and rebuilds the option list from TR'd entries every frame
		// (translation rollout plan, section 2.2). The labels stay the log's vocabulary.
		constexpr const char* const kShapeKeys[] = { "DEM_Shape_Squared", "DEM_Shape_Round" };
		constexpr const char* const kShapeLabels[] = { "Squared", "Round" };
		constexpr int kShapeCount = 2;

		constexpr const char* const kAnchorKeys[] = { "DEM_Corner_TopLeft", "DEM_Corner_TopRight", "DEM_Corner_BottomLeft", "DEM_Corner_BottomRight" };
		constexpr const char* const kAnchorLabels[] = { "Top left", "Top right", "Bottom left", "Bottom right" };
		// 1.9.0: the compass style combo, settings::compass::compassStyle (0 Nordic, 1 Simple).
		constexpr const char* const kCompassStyleKeys[] = { "DEM_CompassStyle_Nordic", "DEM_CompassStyle_Simple" };
		constexpr const char* const kCompassStyleLabels[] = { "Nordic", "Simple" };
		constexpr int kCompassStyleCount = 2;
		constexpr int kAnchorCount = 4;

		constexpr const char* const kLogLevelKeys[] = { "DEM_Log_Trace", "DEM_Log_Debug", "DEM_Log_Info", "DEM_Log_Warning", "DEM_Log_Error", "DEM_Log_Critical", "DEM_Log_Off" };
		constexpr const char* const kLogLevelLabels[] = { "Trace", "Debug", "Info", "Warning", "Error", "Critical", "Off" };
		constexpr int kLogLevelCount = 7;

		// Why a key cannot be bound. ReservedKeyReason() returns an INDEX into these rather than
		// a string, so one answer serves both the English log line and the translated status
		// line the player reads.
		constexpr const char* const kReservedKeys[] = { "DEM_Res_Framework", "DEM_Res_Tab", "DEM_Res_Escape", "DEM_Res_MenuKey", "DEM_Res_Arrows", "DEM_Res_Enter", "DEM_Res_Space" };
		constexpr const char* const kReservedLabels[] = {
			"the menu framework uses it",
			"Tab opens the Tween menu",
			"Escape closes menus",
			"it opens the mod configuration menu",
			"arrow keys drive menu navigation",
			"Enter activates the focused control",
			"Space activates the focused control"
		};
		constexpr int kReservedNone = -1;

		// A Combo whose option list is rebuilt from TR'd entries every frame: store owns the
		// translated bytes for the duration of the call, so the pointers stay valid.
		bool ComboTR(const char* a_label, int* a_current,
					 const char* const* a_keys, const char* const* a_labels, int a_count)
		{
			std::vector<std::string> store;
			store.reserve(static_cast<std::size_t>(a_count));
			for (int i = 0; i < a_count; ++i) { store.emplace_back(strings::TR(a_keys[i], a_labels[i])); }
			std::vector<const char*> items;
			items.reserve(store.size());
			for (const auto& s : store) { items.push_back(s.c_str()); }
			return ImGuiMCP::Combo(a_label, a_current, items.data(), a_count);
		}

		// Substitutes one already-translated word into an already-translated sentence carrying a
		// single %s. Done by find-and-replace rather than snprintf so no runtime format string is
		// ever handed to a printf, and a translation that drops the %s truncates nothing.
		std::string FormatOne(const char* a_format, const char* a_arg)
		{
			std::string out = a_format ? a_format : "";
			const auto at = out.find("%s");
			if (at != std::string::npos) { out.replace(at, 2, a_arg ? a_arg : ""); }
			return out;
		}

		// The framework renders from the renderer's present hook, which is not the thread
		// Scaleform and the rest of the game expect to be talked to. Anything that reaches into
		// the minimap has to be handed to the main thread first.
		void OnMainThread(std::function<void()> a_task)
		{
			// AddUITask, not AddTask (1.7.6): every task queued here talks to Scaleform (Show/Hide, SetShape) or the map
			// camera. SKSE runs UI tasks inside the UI's own message processing, the thread the HUD movie advances on;
			// AddTask's queue runs as a separate BSJobs job on 1.5.97, beside the UI job, so its Scaleform calls raced the
			// HUD movie (the held-slider crashes of 2026-10-25).
			if (auto* taskInterface = SKSE::GetTaskInterface())
			{
				taskInterface->AddUITask(std::move(a_task));
			}
		}

		// The bundled header reaches ImGui through the framework's exported cimgui entry points.
		// Older builds of SKSE Menu Framework do not export them, and every widget call in
		// Render() would then call through a null function pointer, so refuse to register
		// unless the ones this panel needs are all there.
		bool HasRequiredExports()
		{
			// These are the exported names the ImGuiMCP wrappers actually resolve, which is not
			// always the name of the function being called: the varargs ones forward to a
			// va_list variant, so TextDisabled resolves igTextDisabledV, not igTextDisabled.
			// Probing the wrong name lets Register() succeed and then jump through a null
			// pointer on the first draw, which is exactly what this guard exists to stop.
			constexpr const char* required[] = {
				"AddSectionItem",
				"igTextV",
				"igTextDisabledV",
				"igTextWrappedV",
				"igSetTooltipV",
				"igSeparatorText",
				"igSeparator",
				"igCheckbox",
				"igCombo_Str_arr",
				"igSliderFloat",
				// precise::SliderFloat (include/PreciseSlider.h, rule 68) asks these to tell a nudge from a drag.
				"igIsKeyDown_Nil",
				"igIsMouseDown_Nil",
				"igNavMoveRequestCancel",   // the selected slider keeps the arrow keys (NudgeableSlider)
				"igInputInt",
				"igIsKeyPressed_Bool",
				"igIsItemClicked",
				"igIsItemActive",
				"igIsItemHovered",
				"igButton",
				"igSameLine",
				"igSpacing",
				"igIndent",
				"igUnindent",
				"igPushItemWidth",
				"igPopItemWidth",
				// Toggle() - the on/off switch every boolean setting now renders as
				// instead of a tick-box (utils/Toggle.h, CLAUDE.md rule 32).
				"igGetCursorScreenPos",
				"igGetWindowDrawList",
				"igGetFrameHeight",
				"igInvisibleButton",
				"igPushID_Str",
				"igPopID",
				"ImDrawList_AddRectFilled",
				"ImDrawList_AddCircleFilled"
			};

			for (const char* name : required)
			{
				if (!GetMenuFrameworkFunction<void*>(name))
				{
					logger::warn("SKSE Menu Framework does not export \"{}\"", name);

					return false;
				}
			}

			return true;
		}

		// Heartbeat proving the settings panel is actually on screen.
		//
		// The framework offers no "menu closed" callback, but Render() only runs while the menu
		// is open, so a recent draw IS the open signal. Written on the render thread, read on the
		// input thread, hence atomic. Milliseconds since an arbitrary epoch; only differences are
		// ever used.
		std::atomic<std::int64_t> panelLastDrawnMs{ 0 };

		std::int64_t NowMs()
		{
			return std::chrono::duration_cast<std::chrono::milliseconds>(
					   std::chrono::steady_clock::now().time_since_epoch())
				.count();
		}

		void MarkPanelDrawn() { panelLastDrawnMs.store(NowMs(), std::memory_order_relaxed); }

		// 500 ms is generously longer than any frame the game will draw while a menu is open, and
		// far shorter than a human can close a menu and press an unrelated key.
		bool PanelIsOpen()
		{
			const std::int64_t last = panelLastDrawnMs.load(std::memory_order_relaxed);
			return last != 0 && (NowMs() - last) < 500;
		}

		// DirectInput scan codes - the same table GetIDCode() reports and Controls.cpp compares
		// against. Confirmed live 2026-08-26: Escape reported 1, Tab 15, F1 59, K 37, L 38.
		constexpr std::int32_t kScanEscape = 0x01;
		constexpr std::int32_t kScanTab = 0x0F;
		constexpr std::int32_t kScanEnter = 0x1C;
		constexpr std::int32_t kScanSpace = 0x39;
		constexpr std::int32_t kScanUp = 0xC8;
		constexpr std::int32_t kScanLeft = 0xCB;
		constexpr std::int32_t kScanRight = 0xCD;
		constexpr std::int32_t kScanDown = 0xD0;

		// Is the framework currently running ImGui's own keyboard navigation?
		//
		// Asked at runtime rather than assumed, because it decides how many keys are off limits
		// and stock SMF has been observed both ways. There is no "which key is nav" export to
		// query - the whole cimgui surface is exported but nothing reports a nav binding - so the
		// closest honest answer is to read the config flag ImGui itself acts on. Returns false if
		// the export is missing or IO is null, which errs toward allowing a bind rather than
		// blocking one on a guess.
		bool ImGuiKeyboardNavEnabled()
		{
			auto* io = ImGuiMCP::GetIO();

			if (!io)
			{
				logger::trace("ImGuiKeyboardNavEnabled: GetIO() returned null; assuming nav off");
				return false;
			}

			return (io->ConfigFlags & ImGuiMCP::ImGuiConfigFlags_NavEnableKeyboard) != 0;
		}

		// DirectInput scan code for a key NAME as SKSE Menu Framework writes it in its own INI.
		// Only the names a person would plausibly set as a menu toggle - if it is not here the
		// caller treats the key as unknown rather than guessing, which errs toward allowing a
		// bind rather than refusing one for the wrong reason.
		std::int32_t KeyNameToScanCode(std::string a_name)
		{
			for (auto& c : a_name)
			{
				c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
			}

			static const std::map<std::string, std::int32_t> table = {
				{ "ESCAPE", 0x01 }, { "TAB", 0x0F }, { "ENTER", 0x1C }, { "RETURN", 0x1C },
				{ "SPACE", 0x39 }, { "BACKSPACE", 0x0E },
				{ "F1", 0x3B }, { "F2", 0x3C }, { "F3", 0x3D }, { "F4", 0x3E },
				{ "F5", 0x3F }, { "F6", 0x40 }, { "F7", 0x41 }, { "F8", 0x42 },
				{ "F9", 0x43 }, { "F10", 0x44 }, { "F11", 0x57 }, { "F12", 0x58 },
				{ "A", 0x1E }, { "B", 0x30 }, { "C", 0x2E }, { "D", 0x20 }, { "E", 0x12 },
				{ "F", 0x21 }, { "G", 0x22 }, { "H", 0x23 }, { "I", 0x17 }, { "J", 0x24 },
				{ "K", 0x25 }, { "L", 0x26 }, { "M", 0x32 }, { "N", 0x31 }, { "O", 0x18 },
				{ "P", 0x19 }, { "Q", 0x10 }, { "R", 0x13 }, { "S", 0x1F }, { "T", 0x14 },
				{ "U", 0x16 }, { "V", 0x2F }, { "W", 0x11 }, { "X", 0x2D }, { "Y", 0x15 },
				{ "Z", 0x2C },
				{ "0", 0x0B }, { "1", 0x02 }, { "2", 0x03 }, { "3", 0x04 }, { "4", 0x05 },
				{ "5", 0x06 }, { "6", 0x07 }, { "7", 0x08 }, { "8", 0x09 }, { "9", 0x0A },
				{ "INSERT", 0xD2 }, { "DELETE", 0xD3 }, { "HOME", 0xC7 }, { "END", 0xCF },
				{ "PAGEUP", 0xC9 }, { "PAGEDOWN", 0xD1 },
				{ "MINUS", 0x0C }, { "EQUALS", 0x0D }, { "BACKSLASH", 0x2B },
				{ "LEFTBRACKET", 0x1A }, { "RIGHTBRACKET", 0x1B }, { "TILDE", 0x29 },
				{ "SEMICOLON", 0x27 }, { "APOSTROPHE", 0x28 }, { "COMMA", 0x33 },
				{ "PERIOD", 0x34 }, { "SLASH", 0x35 }, { "CAPSLOCK", 0x3A }
			};

			const auto it = table.find(a_name);

			return it != table.end() ? it->second : 0;
		}

		// Which key opens the framework's own menu?
		//
		// Found by reading SKSE Menu Framework's own INI - `[General] ToggleKey`, default F1 -
		// rather than hardcoding a guess, so it follows the player if they change it. The path
		// is resolved the same way this mod resolves its own INI, so under Mod Organizer 2 the
		// VFS hands back whichever copy actually wins the load order (on the machine this was
		// found on, an "INIs and Configs" mod overrides the framework's own copy - both said F1,
		// but only one of them was the file the game reads).
		//
		// Cached: read once, on first use, not per keypress.
		//
		// Why it matters: binding the hide key to F1 was accepted, and then F1 both opened the
		// settings menu and toggled the minimap. Found in testing on 2026-08-26.
		std::int32_t FrameworkToggleKeyCode()
		{
			static const std::int32_t cached = []() -> std::int32_t {
				std::error_code ec;
				const auto path = std::filesystem::current_path(ec)
									  .append("Data\\SKSE\\Plugins")
									  .append("SKSEMenuFramework.ini");

				if (ec)
				{
					logger::debug("FrameworkToggleKeyCode: could not resolve the working directory; "
								  "the framework's toggle key will not be reserved");
					return 0;
				}

				std::ifstream file(path);

				if (!file)
				{
					logger::debug("FrameworkToggleKeyCode: {} not found; the framework's toggle key "
								  "will not be reserved", path.string());
					return 0;
				}

				std::string line;

				while (std::getline(file, line))
				{
					// Strip comments and whitespace before matching, so "; ToggleKey = F2" is not
					// mistaken for a live setting.
					const auto comment = line.find_first_of(";#");

					if (comment != std::string::npos)
					{
						line.erase(comment);
					}

					const auto eq = line.find('=');

					if (eq == std::string::npos)
					{
						continue;
					}

					std::string key = line.substr(0, eq);
					std::string value = line.substr(eq + 1);

					const auto trim = [](std::string& a_s) {
						const auto b = a_s.find_first_not_of(" \t\r\n");
						const auto e = a_s.find_last_not_of(" \t\r\n");
						a_s = (b == std::string::npos) ? std::string{} : a_s.substr(b, e - b + 1);
					};

					trim(key);
					trim(value);

					// ToggleKey only - deliberately NOT ToggleKeyGamePad, which names a controller
					// button ("LB"), not a keyboard scan code, and cannot collide with a keybind.
					if (_stricmp(key.c_str(), "ToggleKey") != 0)
					{
						continue;
					}

					const std::int32_t code = KeyNameToScanCode(value);

					if (code != 0)
					{
						logger::info("Framework menu toggle key is \"{}\" (scan code {}); it will "
									 "not be offered as a bind", value, code);
					}
					else
					{
						logger::warn("Framework menu toggle key \"{}\" is not a name this plugin "
									 "recognises; it cannot be reserved", value);
					}

					return code;
				}

				logger::debug("FrameworkToggleKeyCode: no ToggleKey entry in SKSEMenuFramework.ini");

				return 0;
			}();

			return cached;
		}

		// FORWARD COMPATIBILITY WITH THE SMF/ImGui REMAKE.
		//
		// Everything below infers which keys the framework has taken, because stock SMF cannot be
		// asked: it exports the whole cimgui surface but nothing that reports a nav binding. The
		// remake is the fix, and this is the contract it should honour so that this mod - and any
		// other - stops having to infer:
		//
		//     extern "C" __declspec(dllexport)
		//     std::uint32_t SMF_GetReservedKeyCodes(std::int32_t* a_buffer, std::uint32_t a_capacity);
		//
		// Fills a_buffer with the DirectInput scan codes the framework currently consumes (nav,
		// activate, back - whatever its Controls page has them set to) and returns how many it
		// wrote; called with a null buffer it returns the count required. DirectInput scan codes
		// specifically, because that is what RE::ButtonEvent::GetIDCode() reports and therefore
		// what a keybind is stored as - returning ImGuiKey values would make every caller repeat
		// a mapping the framework is far better placed to do once.
		//
		// Once that export exists this returns its answer and the inference below never runs, so
		// a player who rebinds nav on the remake's Controls page immediately gets the right keys
		// refused here, with no change to this mod at all.
		bool FrameworkReportsReservedKeys(std::vector<std::int32_t>& a_out)
		{
			using func_t = std::uint32_t (*)(std::int32_t*, std::uint32_t);
			static const auto func = GetMenuFrameworkFunction<func_t>("SMF_GetReservedKeyCodes");

			if (!func)
			{
				return false;
			}

			const std::uint32_t needed = func(nullptr, 0);

			if (needed == 0)
			{
				a_out.clear();
				return true;
			}

			a_out.resize(needed);
			const std::uint32_t written = func(a_out.data(), needed);
			a_out.resize(written < needed ? written : needed);

			return true;
		}

		// kReservedNone means the key is fine to bind; anything else is an index into
		// kReservedKeys / kReservedLabels - the reason it is not, phrased for the player rather
		// than for the log. An index rather than a string so the caller can log the English and
		// show the player the translation from the one answer.
		int ReservedKeyReason(std::int32_t a_code)
		{
			// Preferred path once the remake ships - ask the framework instead of inferring.
			std::vector<std::int32_t> reported;

			if (FrameworkReportsReservedKeys(reported))
			{
				if (std::find(reported.begin(), reported.end(), a_code) != reported.end())
				{
					return 0;
				}

				return kReservedNone;
			}

			// Always off limits regardless of framework configuration: these are the game's own
			// menu keys, and binding one costs the player that key everywhere.
			if (a_code == kScanTab)
			{
				return 1;
			}

			if (a_code == kScanEscape)
			{
				return 2;
			}

			// The framework's own menu key, read from its INI at runtime rather than assumed.
			// Binding this used to be accepted, and then the one key both opened the settings
			// menu and toggled the minimap.
			if (a_code != 0 && a_code == FrameworkToggleKeyCode())
			{
				return 3;
			}

			// Conditional: only reserved while the framework actually drives ImGui navigation
			// from the keyboard. When it does not, these are ordinary keys and there is no reason
			// to refuse them.
			if (ImGuiKeyboardNavEnabled())
			{
				switch (a_code)
				{
				case kScanUp:
				case kScanDown:
				case kScanLeft:
				case kScanRight:
					return 4;
				case kScanEnter:
					return 5;
				case kScanSpace:
					return 6;
				default:
					break;
				}
			}

			return kReservedNone;
		}

		// Runs on the framework's input thread. Only ever writes the scan code and clears the
		// target, so there is nothing here that needs the main thread.
		bool __stdcall OnInputEvent(RE::InputEvent* a_event)
		{
			auto* buttonEvent = a_event ? a_event->AsButtonEvent() : nullptr;

			// IsPressed() (any nonzero value) rather than IsDown() (only the very first frame
			// of the press): the framework's own contract for when this callback fires and
			// with which frame of the event is undocumented, so accepting any pressed frame is
			// the more robust match. Only capturing once is handled below by clearing the
			// target, not by requiring a particular frame.
			if (!buttonEvent || !buttonEvent->IsPressed())
			{
				return false;
			}

			// Keyboard only, to match what Controls.cpp compares against. Storing a mouse
			// IDCode here would bind a code that also matches a low keyboard scan code.
			if (buttonEvent->GetDevice() != RE::INPUT_DEVICE::kKeyboard)
			{
				return false;
			}

			const auto code = static_cast<std::int32_t>(buttonEvent->GetIDCode());

			const BindTarget target = bindTarget.load();

			if (target != BindTarget::kNone)
			{
				// A stale arm must never eat a gameplay keypress. The panel only draws while the
				// menu is open, so if it has not drawn recently the menu is closed and this arm is
				// left over - drop it and let the key through untouched.
				if (!PanelIsOpen())
				{
					logger::debug("Bind still armed with the settings panel closed; disarming and "
								  "letting key code {} through", code);
					bindTarget.store(BindTarget::kNone);
					return false;
				}

				// Refuse keys the menu itself needs. Binding one used to succeed silently and cost
				// the player that key: Tab was captured, stored as the hide key, and then toggled
				// the minimap every time the Tween menu opened (2026-08-26 report). Leave the bind
				// ARMED so a different key can just be pressed, and do NOT swallow - the key still
				// has to do its normal job.
				if (const int reason = ReservedKeyReason(code); reason != kReservedNone)
				{
					logger::info("Refusing to bind key code {} - {}", code, kReservedLabels[reason]);
					statusMessage = FormatOne(strings::TR("DEM_StatusKeyReserved", "That key is reserved (%s). Press a different key."),
											  strings::TR(kReservedKeys[reason], kReservedLabels[reason]));
					return false;
				}

				// Refuse a key the other binding already owns. Nothing checked this before, so
				// binding hide to L while zoom was already L was accepted without a word.
				const std::int32_t otherCode = (target == BindTarget::kHide)
												   ? settings::controls::zoomToggleKeyCode
												   : settings::controls::hideKeyCode;
				// The English name goes to the log; the translated one goes to the player.
				const char* otherName = (target == BindTarget::kHide) ? "zoom toggle" : "hide";
				const char* otherNameText = (target == BindTarget::kHide)
												? strings::TR("DEM_KeyRoleZoomToggle", "zoom toggle")
												: strings::TR("DEM_KeyRoleHide", "hide");

				if (code != 0 && code == otherCode)
				{
					logger::info("Refusing to bind key code {} - already the {} key", code, otherName);
					statusMessage = FormatOne(strings::TR("DEM_StatusKeyTaken", "That key is already the %s key. Press a different key."), otherNameText);
					return false;
				}

				if (target == BindTarget::kHide)
				{
					settings::controls::hideKeyCode = code;
					logger::debug("Hide key bound to key code {}", code);
				}
				else if (target == BindTarget::kZoom)
				{
					settings::controls::zoomToggleKeyCode = code;
					logger::debug("Zoom toggle key bound to key code {}", code);
				}

				statusMessage.clear();
				bindTarget.store(BindTarget::kNone);

				// Swallow it, so binding a key does not also trigger whatever it is bound to.
				return true;
			}

			// Deliberately not swallowing arrow keys for NudgeableSlider here - by request,
			// this mod does not try to claim exclusive input away from gamepad-equivalent menu
			// navigation elsewhere on screen. NudgeableSlider's own nudge is independent of
			// this callback either way (it reads ImGui's own key state through the framework's
			// separate hook), so it is unaffected by removing this.
			return false;
		}

		// Is any of the four arrow keys down this frame? The selected slider owns them while held.
		bool ArrowKeyHeld()
		{
			return ImGuiMCP::IsKeyDown(ImGuiMCP::ImGuiKey_LeftArrow) || ImGuiMCP::IsKeyDown(ImGuiMCP::ImGuiKey_RightArrow) ||
			       ImGuiMCP::IsKeyDown(ImGuiMCP::ImGuiKey_UpArrow) || ImGuiMCP::IsKeyDown(ImGuiMCP::ImGuiKey_DownArrow);
		}

		// A slider that the arrow keys can also nudge, once it has been clicked. Dragging is
		// hopeless for the last decimal place, and the framework does not turn on ImGui's own
		// keyboard navigation, so this tracks the selection itself rather than changing a
		// setting shared with every other mod's page.
		// 1.7.5 (rule 68): drawn through precise::SliderFloat, and the arrow-key nudge moves one unit of the digit the
		// format shows ("%.3f" -> 0.001) instead of a fixed step. A frame where the slider itself already moved the
		// value (ImGui's own keyboard navigation, which a framework with it switched on drives) adds no second nudge.
		bool NudgeableSlider(const char* a_label, float* a_value, float a_min, float a_max, const char* a_format)
		{
			bool changed = precise::SliderFloat(a_label, a_value, a_min, a_max, a_format);

			if (ImGuiMCP::IsItemClicked() || ImGuiMCP::IsItemActive())
			{
				selectedSlider = a_label;
			}

			if (selectedSlider == a_label)
			{
				const float step = static_cast<float>(precise::Step(a_format));
				float nudge = 0.0F;

				if (ImGuiMCP::IsKeyPressed(ImGuiMCP::ImGuiKey_LeftArrow) || ImGuiMCP::IsKeyPressed(ImGuiMCP::ImGuiKey_DownArrow))
				{
					nudge -= step;
				}
				if (ImGuiMCP::IsKeyPressed(ImGuiMCP::ImGuiKey_RightArrow) || ImGuiMCP::IsKeyPressed(ImGuiMCP::ImGuiKey_UpArrow))
				{
					nudge += step;
				}

				if (nudge != 0.0F && !changed)
				{
					*a_value = std::clamp(*a_value + nudge, a_min, a_max);
					changed = true;
				}
				// The arrow is this slider's: cancel the keyboard-navigation move ImGui made from it. Without it (test
				// 36ae, 2026-10-24) the first press stepped the value AND moved focus to "Set to current" beside it.
				// Cancelled on EVERY frame an arrow is held, not only on the frames the nudge fires (test d844,
				// 2026-10-25): ImGui repeats a navigation move on its own faster schedule (KeyRepeatDelay x0.72, rate
				// x0.80 - 0.198 s / 0.040 s against the nudge's 0.275 s / 0.050 s), so from ~0.2 s into a hold the
				// moves landed on frames with no nudge, nothing cancelled them, and focus walked to the button.
				if (nudge != 0.0F || ArrowKeyHeld())
				{
					ImGuiMCP::NavMoveRequestCancel();
				}

				ImGuiMCP::SameLine();
				ImGuiMCP::TextDisabled("<-->");
			}

			return changed;
		}

		// WHICH TEXT IS DIM AND WHICH IS NOT - the rule for this page, and for every page in this
		// project (see PLANNED-UPDATES.md, "help/description text is too dark to read").
		//
		// ImGuiMCP::TextDisabled renders at ImGuiCol_TextDisabled, about 50% grey. That colour
		// means "this is unavailable", and against SKSE Menu Framework's dark background it is
		// close to unreadable. It is correct for MARKERS - the "(?)" below, the "<-->" separator -
		// which are meant to recede and carry no words anyone has to read.
		//
		// It is wrong for PROSE. Anything a reader actually has to read - what a slider does, a
		// "no key set" state, an instruction telling the player what to do in game - uses
		// ImGuiMCP::Text (or TextWrapped when it runs long) so it inherits the theme's own text
		// colour and therefore matches the headings at the top of the page exactly, which is what
		// was asked for. Using Text rather than a hardcoded colour also keeps it correct if the
		// framework's theme ever changes, and needs no export this panel is not already probing
		// for in HasRequiredExports.
		//
		// There is NO exception for "footnotes". The INI path at the bottom of the page was
		// originally left dim on that reasoning and it was the one thing still unreadable in
		// game. If it carries information, it is readable.
		void HelpMarker(const char* a_description)
		{
			ImGuiMCP::SameLine();
			ImGuiMCP::TextDisabled("(?)");

			if (ImGuiMCP::IsItemHovered())
			{
				ImGuiMCP::SetTooltip("%s", a_description);
			}
		}

		// A key-code box plus a Bind button that captures the next keypress into it. Shared by
		// the hide key and the zoom key so the two behave identically.
		// a_label arrives ALREADY translated (its key is at the call site); a_logName is the
		// English name the log keeps; a_idSuffix ("##hide", "##zoom") is the ImGui id
		// disambiguator and is never part of the translated text.
		void KeyBindRow(const char* a_label, const char* a_logName, std::int32_t* a_keyCode, BindTarget a_target, const char* a_idSuffix)
		{
			const std::string inputLabel = std::string(a_label) + a_idSuffix;

			int keyCode = *a_keyCode;
			if (ImGuiMCP::InputInt(inputLabel.c_str(), &keyCode))
			{
				*a_keyCode = keyCode < 0 ? 0 : keyCode;
				logger::debug("{} set to {} (typed)", a_logName, *a_keyCode);
			}

			ImGuiMCP::SameLine();

			if (bindTarget.load() == a_target)
			{
				const std::string cancelLabel = std::string(strings::TR("DEM_PressAKey", "Press a key... (cancel)")) + a_idSuffix;
				if (ImGuiMCP::Button(cancelLabel.c_str()))
				{
					bindTarget.store(BindTarget::kNone);
					logger::debug("{} bind cancelled", a_logName);
				}
			}
			else
			{
				const std::string bindLabel = std::string(strings::TR("DEM_Bind", "Bind")) + a_idSuffix;
				if (ImGuiMCP::Button(bindLabel.c_str()))
				{
					bindTarget.store(a_target);
					logger::debug("{} bind started; waiting for a keypress", a_logName);
				}
			}
		}

		void RenderDisplaySection()
		{
			using namespace settings;

			ImGuiMCP::SeparatorText(strings::TR("DEM_SecDisplay", "Display"));


			bool changed = false;

			// Everything below feeds `changed`, which is acted on at the end of the section.
			int anchor = static_cast<int>(display::anchor);
			if (ComboTR(strings::TR("DEM_Corner", "Corner"), &anchor, kAnchorKeys, kAnchorLabels, kAnchorCount))
			{
				display::anchor = static_cast<std::uint32_t>(anchor);
				changed = true;
			}
			HelpMarker(strings::TR("DEM_HelpCorner", "Which screen corner the minimap sits in. With both offsets at 0 the artwork lines up flush with that corner."));

			// Each corner keeps its own nudge, so switching corners does not lose the
			// adjustment made to the one you were on.
			const int offsetCorner = display::AnchorIndex();

			changed |= NudgeableSlider(strings::TR("DEM_OffsetX", "Offset X"), &display::offsetX[offsetCorner], -600.0F, 600.0F, "%.0f px");
			HelpMarker(strings::TR("DEM_HelpOffsetX", "Nudge from the corner, in screen pixels. Positive is always rightwards, whichever corner is anchored. Each corner remembers its own pair."));

			changed |= NudgeableSlider(strings::TR("DEM_OffsetY", "Offset Y"), &display::offsetY[offsetCorner], -600.0F, 600.0F, "%.0f px");
			HelpMarker(strings::TR("DEM_HelpOffsetY", "Nudge from the corner, in screen pixels. Positive is always downwards, whichever corner is anchored. Each corner remembers its own pair."));

			ImGuiMCP::Text(strings::TR("DEM_EditingOffset", "Editing the %s offset."),
						   strings::TR(kAnchorKeys[offsetCorner], kAnchorLabels[offsetCorner]));

			// The upper end is whatever keeps the minimap within a quarter of the screen, so
			// the slider cannot ask for a size the plugin will refuse to apply.
			auto* sized = DEM::Minimap::GetSingleton();
			const float maxScale = sized ? sized->GetMaxScale() : display::kScaleSliderMax;

			display::scale = std::clamp(display::scale, display::kScaleSliderMin, maxScale);

			changed |= NudgeableSlider(strings::TR("DEM_Scale", "Scale"), &display::scale, display::kScaleSliderMin, maxScale, "%.2f");
			HelpMarker(strings::TR("DEM_HelpScale", "Size of the minimap. 1.00 is the size the artwork was drawn at. The top of the range is capped so the minimap stays within a quarter of the screen."));

			ImGuiMCP::Text(strings::TR("DEM_LargestAllowed", "Largest allowed: %.2f (a quarter of the screen)"), maxScale);

			// The stored value never leaves the range the page allows: typed entry is clamped inside the slider
			// (precise::SliderFloat draws with ImGuiSliderFlags_AlwaysClamp), and this catches every other way in.
			display::scale = std::clamp(display::scale, display::kScaleSliderMin, maxScale);

			if (changed)
			{
				const AppliedDisplay want{ true, display::anchor, display::offsetX[offsetCorner], display::offsetY[offsetCorner],
					display::scale };
				const bool differs = !lastQueuedDisplay.valid || want.anchor != lastQueuedDisplay.anchor ||
				                     std::abs(want.offsetX - lastQueuedDisplay.offsetX) > 0.001F ||
				                     std::abs(want.offsetY - lastQueuedDisplay.offsetY) > 0.001F ||
				                     std::abs(want.scale - lastQueuedDisplay.scale) > 0.0001F;

				if (differs)
				{
					lastQueuedDisplay = want;
					// 1.7.6: a REQUEST, not a queued apply. The minimap applies it on the HUD movie's own thread, at most
					// once per 120 ms and always with the latest values, so a held arrow or a fast drag ends in one apply
					// of the final value (RequestDisplayApply in MiniMap.h has the crash this replaced).
					if (auto* target = DEM::Minimap::GetSingleton())
					{
						target->RequestDisplayApply();
					}
				}
				else
				{
					logger::trace("Display section reported a change with the same values; not re-applying");
				}
			}

			int shape = static_cast<int>(display::shape);
			if (ComboTR(strings::TR("DEM_Shape", "Shape"), &shape, kShapeKeys, kShapeLabels, kShapeCount))
			{
				display::shape = static_cast<std::uint32_t>(shape);

				OnMainThread([]() {
					if (auto* minimap = DEM::Minimap::GetSingleton())
					{
						minimap->ApplyShapeSetting();
					}
				});
			}
			HelpMarker(strings::TR("DEM_HelpShape", "Whether the minimap is drawn as a square or as a circle."));

			auto* minimap = DEM::Minimap::GetSingleton();

			if (minimap && minimap->IsReady())
			{
				bool shown = minimap->IsShown();
				if (ImGuiMCP::Toggle(strings::TR("DEM_ShowMinimap", "Show minimap"), &shown))
				{
					// This is the deliberate choice, so it persists (default a_persist = true)
					// and doubles as the on-start setting. The hide KEY deliberately does not -
					// it only changes what is on screen right now.
					OnMainThread([shown]() {
						if (auto* target = DEM::Minimap::GetSingleton())
						{
							shown ? target->Show() : target->Hide();
						}
					});
				}
				HelpMarker(strings::TR("DEM_HelpShowMinimap", "Hides or shows the minimap right now, and remembers the choice for the next time you play."));
			}
			else
			{
				if (ImGuiMCP::Toggle(strings::TR("DEM_ShowOnStart", "Show minimap on game start"), &display::showOnGameStart))
				{
					logger::debug("Show on game start set to {}", display::showOnGameStart);
				}
				HelpMarker(strings::TR("DEM_HelpShowOnStart", "The minimap has not been built yet, so this only sets what happens once it is."));
			}
		}

		void RenderZoomSection()
		{
			using namespace settings;

			ImGuiMCP::SeparatorText(strings::TR("DEM_SecMapZoom", "Map zoom"));

			// The key, and the two levels it alternates between, do not need the minimap to
			// exist - only the live slider and "Set to current" do, since those talk to the
			// camera. Keeping the key controls out from behind that gate is what makes it
			// possible to bind or type the zoom key before the minimap has loaded.
			KeyBindRow(strings::TR("DEM_ZoomToggleKey", "Zoom toggle key"), "Zoom toggle key", &controls::zoomToggleKeyCode, BindTarget::kZoom, "##zoom");
			HelpMarker(strings::TR("DEM_HelpZoomToggleKey", "Press this key to jump between the two zoom levels below, instead of holding the control key and scrolling. 0 disables it."));

			if (controls::zoomToggleKeyCode == 0)
			{
				ImGuiMCP::Text("%s", strings::TR("DEM_NoZoomKey", "No zoom key set."));
			}

			ImGuiMCP::Spacing();

			auto* minimap = DEM::Minimap::GetSingleton();
			const bool ready = minimap && minimap->IsReady();

			if (NudgeableSlider(strings::TR("DEM_DefaultZoom", "Default zoom"), &controls::zoomDefault, 0.0F, 1.0F, "%.3f"))
			{
				logger::debug("Default zoom set to {:.3f}", controls::zoomDefault);
			}
			if (ready)
			{
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button((std::string(strings::TR("DEM_SetToCurrent", "Set to current")) + "##default").c_str()))
				{
					controls::zoomDefault = minimap->GetMapZoom();
					logger::debug("Default zoom set to current camera zoom {:.3f}", controls::zoomDefault);
				}
			}

			if (NudgeableSlider(strings::TR("DEM_ZoomedIn", "Zoomed in"), &controls::zoomZoomedIn, 0.0F, 1.0F, "%.3f"))
			{
				logger::debug("Zoomed-in zoom set to {:.3f}", controls::zoomZoomedIn);
			}
			if (ready)
			{
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button((std::string(strings::TR("DEM_SetToCurrent", "Set to current")) + "##zoomedin").c_str()))
				{
					controls::zoomZoomedIn = minimap->GetMapZoom();
					logger::debug("Zoomed-in zoom set to current camera zoom {:.3f}", controls::zoomZoomedIn);
				}
			}
			HelpMarker(strings::TR("DEM_HelpZoomLevels", "The zoom toggle key alternates between these two. Zoom the map where you want it, then press \"Set to current\" to store that level rather than typing a number in units the game does not document."));

			if (!ready)
			{
				ImGuiMCP::TextWrapped("%s", strings::TR("DEM_ZoomNotReady", "Zoom the map in game and use \"Set to current\" once the minimap is running - the numbers above are in the camera's own units, which are not documented."));

				return;
			}

			ImGuiMCP::Spacing();

			// Read back from the camera every frame rather than keeping our own copy, so the
			// slider shows where the zoom actually ended up after the game clamped it.
			float live = minimap->GetMapZoom();
			if (NudgeableSlider(strings::TR("DEM_LiveZoom", "Live zoom"), &live, 0.0F, 1.0F, "%.3f"))
			{
				logger::debug("Live zoom set to {:.3f}", live);

				OnMainThread([live]() {
					if (auto* target = DEM::Minimap::GetSingleton())
					{
						target->SetMapZoom(live);
					}
				});
			}
			HelpMarker(strings::TR("DEM_HelpLiveZoom", "How far the minimap is zoomed in, right now. The game applies its own limits, so the value can settle somewhere other than where you left it."));
		}

		// The built-in compass (author request, 2026-08-31: players must be able to switch the
		// compass off entirely, not only have it appear whenever the minimap is hidden).
		void RenderCompassSection()
		{
			using namespace settings;

			ImGuiMCP::SeparatorText(strings::TR("DEM_SecCompass", "Compass"));

			ImGuiMCP::Toggle(strings::TR("DEM_CompassRing", "Compass ring"), &compass::compassRing);
			HelpMarker(strings::TR("DEM_HelpCompassRing", "The compass ring that takes the minimap's corner while the map is hidden. Off = nothing is drawn there when the map is hidden."));

			int style = static_cast<int>(compass::compassStyle);
			if (ComboTR(strings::TR("DEM_CompassStyle", "Compass style"), &style, kCompassStyleKeys, kCompassStyleLabels, kCompassStyleCount))
			{
				compass::compassStyle = static_cast<std::uint32_t>(style);
				logger::debug("Compass style set to {} from the settings page", style == 0 ? "Nordic" : "Simple");
			}
			HelpMarker(strings::TR("DEM_HelpCompassStyle", "Nordic: a carved stone compass whose red arm always points north and whose gold arrow points to the nearest quest objective. Simple: the plain drawn ring with letters."));

			ImGuiMCP::Toggle(strings::TR("DEM_QuestPointer", "Quest pointer"), &compass::questPointer);
			HelpMarker(strings::TR("DEM_HelpQuestPointer", "The vanilla-style quest marker with the distance readout, riding the ring or the visible map. Off = never drawn."));
			ImGuiMCP::Toggle(strings::TR("DEM_QuestPointerTracked", "Tracked quests only"), &compass::questPointerTrackedOnly);
			HelpMarker(strings::TR("DEM_HelpQuestPointerTracked", "On: the pointer follows only the quests you track in the journal, as the game's compass does. Off: it follows the nearest objective of every running quest, including quests you are not tracking."));

			ImGuiMCP::Toggle(strings::TR("DEM_MetricUnits", "Metric units"), &compass::metricUnits);
			HelpMarker(strings::TR("DEM_HelpMetricUnits", "Distance readout in metres instead of feet."));
		}

		void RenderControlsSection()
		{
			using namespace settings;

			ImGuiMCP::SeparatorText(strings::TR("DEM_SecControls", "Controls"));

			KeyBindRow(strings::TR("DEM_HideKey", "Hide key"), "Hide key", &controls::hideKeyCode, BindTarget::kHide, "##hide");
			HelpMarker(strings::TR("DEM_HelpHideKey", "Press this key to show or hide the minimap immediately. 0 disables it."));

			if (controls::hideKeyCode == 0)
			{
				ImGuiMCP::Text("%s", strings::TR("DEM_NoHideKey", "No hide key set."));
			}

			ImGuiMCP::Spacing();

			// Controller (design decision, 2026-08-30): off by default, and the button is the player's choice - every
			// gamepad button already does something, and Steam Input remaps them anyway.
			if (ImGuiMCP::Toggle(strings::TR("DEM_ControllerButton", "Controller: tap to hide, hold to pan"), &controls::gamepadHideButtonEnabled))
			{
				logger::debug("Controller hide/pan button {}", controls::gamepadHideButtonEnabled ? "enabled" : "disabled");
			}
			HelpMarker(strings::TR("DEM_HelpControllerButton", "Off by default. On: tapping the controller button below hides/shows the minimap, holding it pans the map with the RIGHT stick. Pick a button that is free in your layout."));
			if (controls::gamepadHideButtonEnabled)
			{
				int code = controls::panHoldGamepadButton;
				if (ImGuiMCP::InputInt(strings::TR("DEM_ControllerMask", "Controller button (XInput mask)"), &code))
				{
					controls::panHoldGamepadButton = std::max(0, code);
				}
				HelpMarker(strings::TR("DEM_HelpControllerMask", "XInput button masks: 128 = R3 (right stick click), 64 = L3, 256 = LB, 512 = RB, 16 = Start, 32 = Back, 4096 A, 8192 B, 16384 X, 32768 Y."));
			}

			ImGuiMCP::Spacing();

			if (ImGuiMCP::Toggle(strings::TR("DEM_ShowLocationName", "Show location name"), &display::showLocationName))
			{
				logger::debug("Show location name set to {}", display::showLocationName);
			}
			HelpMarker(strings::TR("DEM_HelpShowLocationName", "The location name under the map. Turn this off if your game's language shows missing characters or text running past the frame - the title uses the game's own interface font, which this mod cannot change."));

			if (ImGuiMCP::Toggle(strings::TR("DEM_RotateWithPlayer", "Rotate with the player"), &controls::followPlayerCameraRotation))
			{
				logger::debug("Rotate with player camera set to {}", controls::followPlayerCameraRotation);
			}
			HelpMarker(strings::TR("DEM_HelpRotateWithPlayer", "On: the minimap turns to face where the player is looking. Off: north is always up, like the local map."));
		}

		void RenderDebugSection()
		{
			using namespace settings;

			ImGuiMCP::SeparatorText(strings::TR("DEM_SecDebug", "Debug"));

			int logLevel = static_cast<int>(debug::logLevel);
			if (ComboTR(strings::TR("DEM_LogLevel", "Log level"), &logLevel, kLogLevelKeys, kLogLevelLabels, kLogLevelCount))
			{
				debug::logLevel = static_cast<logger::level>(logLevel);
				logger::set_level(debug::logLevel, debug::logLevel);
				logger::debug("Log level set to {}", kLogLevelLabels[logLevel]);
			}
			HelpMarker(strings::TR("DEM_HelpLogLevel", "How much detail the plugin writes to its log. Leave this on Info unless you are chasing a problem."));
		}

		void RenderButtons()
		{
			ImGuiMCP::SeparatorText("");

			// Save and Reload drive the game's own INISettingCollection, whose handle and
			// Setting objects the main thread also touches through Minimap::Show()/Hide().
			// Queue them rather than racing it from the render thread.
			if (ImGuiMCP::Button(strings::TR("DEM_Save", "Save")))
			{
				statusMessage = strings::TR("DEM_StatusSaving", "Saving...");
				OnMainThread([]() {
					statusMessage = settings::Save() ? strings::TR("DEM_StatusSaved", "Settings saved.")
													 : strings::TR("DEM_StatusSaveFailed", "Could not write the INI. See the log for why.");
				});
			}
			HelpMarker(strings::TR("DEM_HelpSave", "Writes every setting on this page to the plugin's INI so it survives a restart."));

			ImGuiMCP::SameLine();

			if (ImGuiMCP::Button(strings::TR("DEM_ReloadFromIni", "Reload from INI")))
			{
				statusMessage = strings::TR("DEM_StatusReloading", "Reloading...");
				OnMainThread([]() {
					if (settings::Reload())
					{
						ApplyLiveSettings();

						statusMessage = strings::TR("DEM_StatusReloaded", "Settings reloaded from the INI.");
					}
					else
					{
						statusMessage = strings::TR("DEM_StatusReloadFailed", "Could not read the INI. See the log for why.");
					}
				});
			}
			HelpMarker(strings::TR("DEM_HelpReload", "Throws away any change made here since the last save and re-reads the INI from disk. Also picks up edits made to the file by hand."));

			ImGuiMCP::SameLine();

			if (ImGuiMCP::Button(strings::TR("DEM_RestoreDefaults", "Restore defaults")))
			{
				OnMainThread([]() {
					settings::RestoreDefaults();
					ApplyLiveSettings();

					logger::debug("Restored default settings");
				});

				statusMessage = strings::TR("DEM_StatusDefaultsRestored", "Defaults restored. Press Save to keep them.");
			}
			HelpMarker(strings::TR("DEM_HelpRestoreDefaults", "Puts every setting back to the value it has on a fresh install. Nothing is written until you press Save."));

			if (!statusMessage.empty())
			{
				ImGuiMCP::TextWrapped("%s", statusMessage.c_str());
			}

			ImGuiMCP::Spacing();
			// Readable, not dim: a file path is something a person reads and often copies. The
			// first pass left this dim as a "footnote" and it was the one remaining unreadable
			// thing on the page. If it carries information, it is readable - only pure ornament
			// (the "(?)" marker, the "<-->" separator) stays dim.
			ImGuiMCP::Text("%s", settings::GetIniPath().c_str());
		}
	}

	void Register()
	{
		if (!SKSEMenuFramework::IsInstalled())
		{
			logger::info("SKSE Menu Framework is not installed; settings will be read from the INI only");


			return;
		}

		if (!HasRequiredExports())
		{
			logger::warn("The installed SKSE Menu Framework is older than this plugin's settings "
						 "menu needs. Update it to version 3 or newer to configure the minimap in game.");


			return;
		}

		// Only needed for the "Bind" buttons; without it both keys can still be typed in.
		if (GetMenuFrameworkFunction<void*>("RegisterInpoutEvent"))
		{
			inputHook = SKSEMenuFramework::AddInputEvent(OnInputEvent);
		}
		else
		{
			logger::info("SKSE Menu Framework does not export \"RegisterInpoutEvent\"; "
						 "both keys can still be set by typing their scan codes");
		}

		SKSEMenuFramework::SetSection("Dragon's Eye Minimap");
		SKSEMenuFramework::AddSectionItem("Settings", SettingsPanel::Render);

		logger::info("Registered the settings page with SKSE Menu Framework");

		// Resolve the reserved-key picture NOW rather than lazily on the first bind attempt, so
		// "dragonseyeminimap.status" can answer it without the player having had to open the
		// settings page first. FrameworkToggleKeyCode() caches its one INI read internally, so
		// this only moves that read earlier - it does not add one.
		//
		// This is the field that explains the class of bug where one key does two things: binding
		// the hide key to the framework's own menu key was accepted, and then F1 both opened the
		// settings menu and toggled the minimap (found in testing, 2026-08-26).
		std::vector<std::int32_t> reserved;
		const bool frameworkReports = FrameworkReportsReservedKeys(reserved);

	}

	void ApplyLiveSettings()
	{
		lastQueuedDisplay.valid = false;   // applied from outside the display section - the next change always applies

		logger::set_level(settings::debug::logLevel, settings::debug::logLevel);

		DEM::Minimap::BumpContentEpoch(perf::EpochCause::kSettings);

		if (auto* minimap = DEM::Minimap::GetSingleton())
		{
			minimap->RequestDisplayApply();   // applied on the HUD thread, coalesced (1.7.6)
		}

		OnMainThread([]() {
			if (auto* minimap = DEM::Minimap::GetSingleton())
			{
				minimap->ApplyShapeSetting();
			}
		});
	}

	void __stdcall SettingsPanel::Render()
	{
		// Heartbeat for PanelIsOpen(). This function only runs while the framework's menu is
		// actually on screen, so the fact it ran at all is the signal - it is what lets a bind
		// left armed when the menu was closed be detected and dropped instead of eating a
		// keypress during play.
		MarkPanelDrawn();

		// Follows the Apocrypha Menu Framework's Language setting: a string compare per drawn
		// frame, and a reload of this mod's translation file only when that language changed.
		strings::Tick();

		ImGuiMCP::TextWrapped("%s", strings::TR("DEM_Intro", "Changes apply as soon as you make them. Press Save to keep them for the next time you play."));
		ImGuiMCP::Spacing();

		ImGuiMCP::PushItemWidth(260.0F);

		RenderDisplaySection();
		ImGuiMCP::Spacing();

		RenderZoomSection();
		ImGuiMCP::Spacing();

		RenderCompassSection();
		ImGuiMCP::Spacing();

		RenderControlsSection();
		ImGuiMCP::Spacing();

		RenderDebugSection();
		ImGuiMCP::Spacing();

		ImGuiMCP::PopItemWidth();

		RenderButtons();

		// 1.8.0: any setting changed on this page redraws the picture at once, without each control having to say so.
		// Only ever a counter moving, so safe from the framework's render thread.
		static std::uint64_t s_lastFingerprint = settings::Fingerprint();
		if (const std::uint64_t fingerprint = settings::Fingerprint(); fingerprint != s_lastFingerprint)
		{
			s_lastFingerprint = fingerprint;
			DEM::Minimap::BumpContentEpoch(perf::EpochCause::kSettings);
		}
	}
}
