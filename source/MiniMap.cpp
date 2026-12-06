#include "Minimap.h"


#include <numbers>

namespace DEM
{
	bool Minimap::ProcessMessage(RE::UIMessage* a_message)
	{
		if (!localMap)
		{
			InitLocalMap();
		}

		if (localMap && !inputHandler->registered)
		{
			RE::MenuControls::GetSingleton()->AddHandler(inputHandler.get());

			logger::debug("Minimap input handler registered with MenuControls");
		}

		return false;
	}

	void Minimap::RegisterHUDComponent(RE::FxDelegateArgs& a_params)
	{
		RE::HUDObject::RegisterHUDComponent(a_params);
		displayObj.Invoke("AddToHudElements");

		logger::debug("Minimap HUD component registered and added to HudElements");
	}

	void Minimap::InitLocalMap()
	{
#if RUNTIME_LINE == 17
		// The view over CommonLibSSE-NG 7.2's LocalMapMenu - the same size, asserted in Line17.h.
		localMap = static_cast<line17::LocalMapMenu*>(std::malloc(sizeof(line17::LocalMapMenu)));
#else
		localMap = static_cast<RE::LocalMapMenu*>(std::malloc(sizeof(RE::LocalMapMenu)));
#endif
		if (localMap)
		{
			logger::debug("InitLocalMap: allocated LocalMapMenu instance");

			localMap->Ctor();

			// Cache references ///////////////////////////////////////////////////////////////////////
			localMap_ = &localMap->GetRuntimeData();
			cullingProcess = &localMap->localCullingProcess;
			cameraContext = cullingProcess->GetLocalMapCamera();

			// Remove vanilla local map input controller
			RE::MenuControls::GetSingleton()->RemoveHandler(localMap_->inputHandler.get());

			// Set init state /////////////////////////////////////////////////////////////////////////
			localMap_->usingCursor = 0;

			cameraContext->currentState->Begin();

			RE::NiPoint3 playerPos = RE::PlayerCharacter::GetSingleton()->GetPosition();
			cameraContext->SetDefaultStateInitialPosition(playerPos);

			// Open at the zoomed-in preset (request, 2026-09-02: "have it default to the zoomed
			// in position").
			//
			// Until now the mod never set a zoom at all - SetMapZoom was only ever called from
			// the toggle key - so the map opened at whatever the game's own camera happened to
			// be at, and the first press of the zoom key jumped it to fZoomZoomedIn. Applying
			// that preset here makes the opening view the one the player chose, and marking
			// zoomedIn true keeps the toggle honest: the next press goes to the OTHER preset
			// rather than appearing to do nothing.
			//
			// No new setting: fZoomZoomedIn is already the configurable value, so the starting
			// zoom is tunable through the same slider that was always there.
			SetMapZoom(settings::controls::zoomZoomedIn);
			zoomedIn = true;

			logger::debug("InitLocalMap: opening at the zoomed-in preset ({})",
				settings::controls::zoomZoomedIn);

			// Init scaleform /////////////////////////////////////////////////////////////////////////

			// Set to reuse game logic
			localMap_->movieView = view.get();

			view->GetVariable(&localMap_->root, (std::string(DEM::Minimap::path) + ".MapClip").c_str());

			// Assign the HUD mode flags on the minimap clip.
			//
			// THE ROOT CAUSE of the flicker. HUDMovieBaseInstance.ShowElements decides whether an
			// element is drawn with hasOwnProperty(mode) - and the clip owned NONE of the seventeen
			// modes. Not even "All". Measured directly:
			//
			//   HUD mode flags OWNED by the minimap clip: <none>
			//   HUD mode flags MISSING: All, Favor, InventoryMode, ... (all seventeen)
			//
			// So ShowElements hid the minimap EVERY time it ran, whatever the mode. That is why the
			// mode stack read "All" throughout and looked innocent, why disabling ImmersiveHUD,
			// moreHUD and TrueHUD changed nothing, and why reverting the SWF to its last known-good
			// copy changed nothing either.
			//
			// Minimap.as declares the flags as bare timeline vars and only ASSIGNS them inside its
			// Minimap() constructor - which nothing ever invokes. A declared-but-unassigned AS2
			// timeline var does not create an own property, so the declarations alone were worth
			// nothing to hasOwnProperty.
			//
			// Setting them from here rather than in the SWF means it works against any build of the
			// artwork, including the pristine upstream one, and needs no Flash toolchain.
			//
			// Only the gameplay modes. The menu modes are deliberately absent so the HUD can still
			// hide the minimap for the world map, journal, inventory, dialogue and sleep/wait -
			// the author confirmed dialogue and sleep/wait should hide it, and Favor should not.
			{
				constexpr const char* kGameplayModes[] = {
					"All", "Favor", "StealthMode", "Swimming", "HorseMode", "WarHorseMode"
				};

				for (const char* mode : kGameplayModes)
				{
					displayObj.SetMember(mode, RE::GFxValue{ true });
				}

				logger::info("HUD mode flags assigned on the minimap clip: All, Favor, StealthMode, "
							 "Swimming, HorseMode, WarHorseMode - ShowElements can now keep it visible");

				// One-shot ownership report (moved here from the first HUD PreDisplay in 1.7.5): only after the
				// assignment above does "the clip owns no All property" mean something.
				static bool reportedFlags = false;
				if (!reportedFlags)
				{
					reportedFlags = true;
					ReportModeFlagOwnership();
				}
			}

			localMap_->root.Invoke("InitMap");
			localMap_->root.Invoke("SetShape", std::array<RE::GFxValue, 1>{ static_cast<std::uint32_t>(shape) });

			forceMarkerRebuild_ = true;	 // a new movie: build its marker clips at the first chance
			if (!localMap_->root.GetMember("IconDisplay", &localMap_->iconDisplay) || !localMap_->iconDisplay.IsObject())
			{
				logger::debug("InitLocalMap: IconDisplay not reachable yet; Advance will keep retrying (see EnsureIconDisplay)");
			}
			else if (!localMap_->iconDisplay.GetMember("MarkerData", &localMap->markerData))
			{
				logger::debug("InitLocalMap: IconDisplay.MarkerData not reachable yet; Advance will keep retrying (see EnsureIconDisplay)");
			}

			// The Controls clip - the "hold to control/tap to hide" prompt and its buttons -
			// starts visible by default: frame 1 of its own timeline is the label the AS2 side
			// calls "show", and a MovieClip always begins on frame 1 with no script needed to
			// put it there. Upstream relied on FoldControls()/ShowControls() running before the
			// player ever saw it and HideControlsAfter() to fade it out again; neither runs any
			// more, so without this it would sit on screen, showing whatever text was authored
			// into it, for as long as the minimap exists. Setting _visible directly does not
			// depend on the "show"/"fadeOut" frame labels or their animation, unlike gotoAndPlay.
			RE::GFxValue controlsClip;
			if (localMap_->root.GetMember("Controls", &controlsClip) && controlsClip.IsDisplayObject())
			{
				controlsClip.SetMember("_visible", RE::GFxValue{ false });
			}

			// ApplyDisplaySettings() ran once already, from the constructor, before localMap_
			// existed - it bailed out of the title-positioning part of the work back then, so
			// do it again now that LocationName/ClearedHint/LocalMapHolder can actually be
			// reached. Everything else it does is safe to repeat.
			ApplyDisplaySettings();

			// A few more times, on the next real Advance() calls - see the comment on
			// pendingReapplyFrames.
			pendingReapplyFrames = kPendingReapplyFrames;

			// Same reset as the art-swap site: arming the window must also clear any run of
			// quiet frames already counted, or the window can close on its first tick.
			displayStableMs = 0.0F;

			logger::debug("InitLocalMap: scaleform wired up, queued {} reapply frame(s), showOnGameStart {}",
						  pendingReapplyFrames, settings::display::showOnGameStart);

			// Whether the icon display resolved on this first pass decides whether markers work
			// immediately or only once EnsureIconDisplay() catches up, so record both facts here
			// rather than inferring one from the other.

			// Applying the stored value at startup - writing it straight back would be a
			// pointless disk write of a value that came from that same file.
			if (settings::display::showOnGameStart)
			{
				Show(false);
			}
			else
			{
				Hide(false);
			}
		}
		else
		{
			logger::debug("InitLocalMap: allocation of LocalMapMenu failed; minimap will not be functional");

			// The one failure that leaves the minimap dead for the whole session with nothing
			// else to say why - worth a queryable flag of its own.
		}
	}

	bool Minimap::EnsureIconDisplay()
	{
		if (localMap_ == nullptr)
		{
			return false;
		}

		// IsObject(), NOT IsDisplayObject(). IconDisplay is `Map.Display`, declared in the mod's
		// own ActionScript as a plain AS2 class - `class Map.Display`, with no `extends MovieClip`
		// - and constructed as `IconDisplay = new Display(this)` in LocalMap.as. It is a plain
		// object property on the clip, so IsDisplayObject() correctly returns false for it.
		//
		// Testing it with IsDisplayObject() is why the minimap never showed a single marker: the
		// GetMember call succeeded every time and the predicate rejected the result. 1.2.3's
		// retry loop then faithfully retried a test that could never pass.
		if (localMap_->iconDisplay.IsObject())
		{
			return true;
		}

		// Runs from Advance(), so it must not log on every frame it fails - only on the
		// transitions (CLAUDE.md rule 14: never log unconditionally in per-frame code).
		static bool resolvedOnce = false;
		static bool loggedRetrying = false;

		if (!localMap_->root.IsDisplayObject())
		{
			return false;
		}

		if (!localMap_->root.GetMember("IconDisplay", &localMap_->iconDisplay) || !localMap_->iconDisplay.IsObject())
		{
			if (!loggedRetrying)
			{
				logger::debug("EnsureIconDisplay: IconDisplay not present yet; will keep retrying each frame");
				loggedRetrying = true;
			}

			return false;
		}

		// MarkerData is what PopulateData()/RefreshMarkers() write through, so a resolved
		// IconDisplay without it is not actually usable.
		if (!localMap_->iconDisplay.GetMember("MarkerData", &localMap->markerData))
		{
			if (!loggedRetrying)
			{
				logger::debug("EnsureIconDisplay: IconDisplay resolved but MarkerData is not there yet; will keep retrying");
				loggedRetrying = true;
			}

			return false;
		}

		// A (re-)resolved IconDisplay may be a new Display object: its marker clips are not ours to reuse.
		forceMarkerRebuild_ = true;

		if (!resolvedOnce)
		{
			logger::info("IconDisplay resolved; minimap markers are available");
			resolvedOnce = true;

			// Only on the transition, never per frame - this runs from Advance().
		}

		return true;
	}

	namespace
	{
		// The icon types add-ons contribute above Local Map Upgrade's own six (enemy, hostile, guard, dead,
		// teammate, neutral): 6 weapon, 7 armour, 8 container, 9 quest item - the order Local Map Item
		// Markers hands them over in. The tints are the ones its marker extension applies on the real map.
		constexpr std::uint32_t kFirstAddOnIconType = 6;
		constexpr std::uint32_t kAddOnIconTypeCount = 4;
		constexpr std::uint32_t kExtraIconTypeCount = kFirstAddOnIconType + kAddOnIconTypeCount;
		constexpr std::uint32_t kAddOnTints[kAddOnIconTypeCount] = { 16744234, 6990335, 13148747, 8313175 };
		constexpr const char* kSharedSymbol = "NeutralMarker";
	}

	void Minimap::EnsureExtraIconTypes()
	{
		if (!itemMarkersEnabled.load(std::memory_order_relaxed) || !view)
		{
			return;
		}

		// The list lives for the life of the movie, so a check now and then is enough; GetVariable crosses into
		// Scaleform and this runs from Advance().
		if (extraIconTypesRecheck_ > 0)
		{
			--extraIconTypesRecheck_;
			return;
		}

		extraIconTypesRecheck_ = 300;

		RE::GFxValue types;
		if (!view->GetVariable(&types, "_global.Map.MapMarker.ExtraIconTypes") || !types.IsArray())
		{
			static bool loggedMissing = false;
			if (!loggedMissing)
			{
				loggedMissing = true;
				logger::info("Map.MapMarker.ExtraIconTypes is not in the minimap's movie - add-on item markers will not be drawn on it");
			}
			return;
		}

		std::uint32_t n = types.GetArraySize();
		if (n >= kExtraIconTypeCount)
		{
			return;
		}

		const std::uint32_t before = n;
		for (; n < kExtraIconTypeCount; ++n)
		{
			types.PushBack(RE::GFxValue{ kSharedSymbol });
		}

		forceMarkerRebuild_ = true;	 // item markers built before the list was complete attached nothing
		logger::info("Map.MapMarker.ExtraIconTypes completed from {} to {} symbols - the item markers Local Map Item Markers contributes now draw on the minimap", before, n);
	}

	bool Minimap::MarkerSetChanged()
	{
		// What Map.Display.CreateMarkers builds from: per marker the icon type and the undiscovered flag (the name
		// column is not read by it), the add-on icon numbers in ExtraMarkerData, and whether item markers are on.
		// Same set -> same symbol at every index, so the clips already attached are what a rebuild would make;
		// RefreshMarkers then places them. Runs from Advance() every frame: no unconditional logging here.
		auto& icon = localMap_->iconDisplay;

		RE::GFxValue markerData;
		if (!icon.GetMember("MarkerData", &markerData) || !markerData.IsArray())
		{
			static bool warnedNoData = false;
			if (!warnedNoData)
			{
				warnedNoData = true;
				logger::warn("MarkerSetChanged: IconDisplay.MarkerData is not an array; rebuilding the markers every frame as before");
			}
			return true;  // safe default: the pre-1.9.1 behaviour
		}

		const std::uint32_t dataLen = markerData.GetArraySize();
		const std::uint32_t count = dataLen / 3;

		std::uint64_t h = 1469598103934665603ull;  // FNV-1a
		auto mix = [&h](std::uint64_t a_v) {
			for (int b = 0; b < 8; ++b)
			{
				h ^= (a_v >> (b * 8)) & 0xFF;
				h *= 1099511628211ull;
			}
		};

		mix(count);
		mix(itemMarkersEnabled.load(std::memory_order_relaxed) ? 1 : 0);
		for (std::uint32_t i = 0; i < count; ++i)
		{
			RE::GFxValue type, undiscovered;
			markerData.GetElement(i * 3 + 1, &type);
			markerData.GetElement(i * 3 + 2, &undiscovered);
			mix(type.IsNumber() ? static_cast<std::uint64_t>(type.GetNumber()) : 0xFFFFull);
			mix(undiscovered.IsBool() ? (undiscovered.GetBool() ? 1 : 0) : (undiscovered.IsNumber() ? static_cast<std::uint64_t>(undiscovered.GetNumber() != 0.0) : 2));
		}

		RE::GFxValue extra;
		if (icon.GetMember("ExtraMarkerData", &extra) && extra.IsArray())
		{
			const std::uint32_t n = extra.GetArraySize();
			mix(n);
			for (std::uint32_t i = 0; i < n; ++i)
			{
				RE::GFxValue v;
				extra.GetElement(i, &v);
				mix(v.IsNumber() ? static_cast<std::uint64_t>(v.GetNumber()) : 0xFFFFull);
			}
		}

		// The clips the movie holds now: a fresh Display (a reloaded HUD movie) has an empty list, so a count that no
		// longer matches the data rebuilds even when the signature happens to match.
		RE::GFxValue markers;
		const std::uint32_t held = icon.GetMember("markers", &markers) && markers.IsArray() ? markers.GetArraySize() : static_cast<std::uint32_t>(-1);

		const char* reason = nullptr;
		if (forceMarkerRebuild_) { reason = "forced (IconDisplay or icon list changed)"; }
		else if (h != markerSetSignature_) { reason = "marker set changed"; }
		else if (held != count) { reason = "the movie's marker list does not match the data"; }

		if (!reason)
		{
			return false;
		}

		logger::debug("MarkerSetChanged: rebuilding {} marker clip(s) - {} (movie held {}; builds so far {}, frames skipped {})",
			count, reason, static_cast<std::int64_t>(held == static_cast<std::uint32_t>(-1) ? -1 : held),
			markerCreates_.load(std::memory_order_relaxed), markerCreateSkips_.load(std::memory_order_relaxed));

		forceMarkerRebuild_ = false;
		markerSetSignature_ = h;
		return true;
	}

	void Minimap::TintExtraMarkers()
	{
		const auto started = std::chrono::steady_clock::now();
		TintExtraMarkersImpl();
		tintMicros_.fetch_add(static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started).count()), std::memory_order_relaxed);
		tintCalls_.fetch_add(1, std::memory_order_relaxed);
	}

	void Minimap::TintExtraMarkersImpl()
	{
		if (!itemMarkersEnabled.load(std::memory_order_relaxed) || !localMap_ || !localMap_->iconDisplay.IsObject())
		{
			return;
		}

		auto& icon = localMap_->iconDisplay;

		RE::GFxValue extra;
		if (!icon.GetMember("ExtraMarkerData", &extra) || !extra.IsArray())
		{
			return;
		}

		// The add-on types sit at the END of the list (an add-on's markers are appended after Local Map Upgrade's
		// own actors), so read from the tail until a value below the first add-on type.
		const std::uint32_t total = extra.GetArraySize();
		std::uint32_t firstItem = total;
		extraTypesScratch_.clear();
		while (firstItem > 0)
		{
			RE::GFxValue v;
			if (!extra.GetElement(firstItem - 1, &v) || !v.IsNumber() || v.GetNumber() < kFirstAddOnIconType)
			{
				break;
			}
			extraTypesScratch_.push_back(static_cast<std::uint8_t>(v.GetNumber()));
			--firstItem;
		}

		if (firstItem == total)
		{
			return;
		}

		// extraTypesScratch_ holds the tail in reverse; item j of the run is extraTypesScratch_[size-1-j].
		RE::GFxValue markerData, markers;
		if (!icon.GetMember("MarkerData", &markerData) || !markerData.IsArray() ||
			!icon.GetMember("markers", &markers) || !markers.IsArray())
		{
			return;
		}

		const std::uint32_t dataLen = markerData.GetArraySize();
		std::uint32_t slot = 0;		// which ExtraMarkerData entry this icon-type-0 marker takes
		std::uint32_t tinted = 0;

		for (std::uint32_t i = 0; i * 3 + 1 < dataLen; ++i)
		{
			RE::GFxValue iconType;
			if (!markerData.GetElement(i * 3 + 1, &iconType) || !iconType.IsNumber() || iconType.GetNumber() != 0.0)
			{
				continue;
			}

			const std::uint32_t k = slot++;
			if (k < firstItem)
			{
				continue;
			}

			const std::uint32_t type = extraTypesScratch_[extraTypesScratch_.size() - 1 - (k - firstItem)];
			if (type < kFirstAddOnIconType || type >= kExtraIconTypeCount)
			{
				continue;
			}

			RE::GFxValue& transform = itemTintTransforms_[type - kFirstAddOnIconType];
			if (!transform.IsObject())
			{
				const std::uint32_t rgb = kAddOnTints[type - kFirstAddOnIconType];
				const std::array<RE::GFxValue, 8> args{ 0.0, 0.0, 0.0, 1.0, static_cast<double>(rgb >> 16 & 0xFF),
														static_cast<double>(rgb >> 8 & 0xFF), static_cast<double>(rgb & 0xFF), 0.0 };
				if (view)
				{
					view->CreateObject(&transform, "flash.geom.ColorTransform", args.data(), static_cast<std::uint32_t>(args.size()));
				}

				if (!transform.IsObject())
				{
					static bool loggedNoTransform = false;
					if (!loggedNoTransform)
					{
						loggedNoTransform = true;
						logger::warn("could not create flash.geom.ColorTransform - add-on item markers stay uncoloured");
					}
					return;
				}
			}

			RE::GFxValue clip, clipTransform;
			if (markers.GetElement(i, &clip) && clip.IsObject() && clip.GetMember("transform", &clipTransform) && clipTransform.IsObject())
			{
				clipTransform.SetMember("colorTransform", transform);
				++tinted;
			}
		}

		static std::uint32_t lastTinted = static_cast<std::uint32_t>(-1);
		if (tinted != lastTinted)
		{
			lastTinted = tinted;
			logger::debug("TintExtraMarkers: {} add-on item marker(s) coloured on the minimap", tinted);
		}
	}

	std::string Minimap::ExtraMarkersProbeJson()
	{
		if (!localMap_ || !EnsureIconDisplay())
		{
			return R"({"ok":false,"error":"icon display not resolved"})";
		}

		auto& icon = localMap_->iconDisplay;
		auto arrLen = [&](const char* a_name) {
			RE::GFxValue v;
			return icon.GetMember(a_name, &v) && v.IsArray() ? static_cast<int>(v.GetArraySize()) : -1;
		};

		RE::GFxValue types;
		const int typesLen = view && view->GetVariable(&types, "_global.Map.MapMarker.ExtraIconTypes") && types.IsArray() ?
								 static_cast<int>(types.GetArraySize()) : -1;

		int addOn = 0;
		RE::GFxValue extra;
		if (icon.GetMember("ExtraMarkerData", &extra) && extra.IsArray())
		{
			for (std::uint32_t i = 0; i < extra.GetArraySize(); ++i)
			{
				RE::GFxValue v;
				if (extra.GetElement(i, &v) && v.IsNumber() && v.GetNumber() >= kFirstAddOnIconType) { ++addOn; }
			}
		}

		char buf[768];
		std::snprintf(buf, sizeof(buf),
					  R"({"ok":true,"op":"markers","extraIconTypes":%d,"extraMarkerData":%d,"addOnEntries":%d,"markerData":%d,"markers":%d,"itemMarkersEnabled":%s,"hasPostCreateMarkers":%s,"tintCalls":%llu,"tintMicrosTotal":%llu,"markerBuilds":%llu,"markerBuildSkips":%llu})",
					  typesLen, arrLen("ExtraMarkerData"), addOn, arrLen("MarkerData"), arrLen("markers"),
					  itemMarkersEnabled.load() ? "true" : "false", icon.HasMember("PostCreateMarkers") ? "true" : "false",
					  static_cast<unsigned long long>(tintCalls_.load()), static_cast<unsigned long long>(tintMicros_.load()),
					  static_cast<unsigned long long>(markerCreates_.load()), static_cast<unsigned long long>(markerCreateSkips_.load()));
		return buf;
	}

	void Minimap::MeasureStage()
	{
		if (auto* view = displayObj.GetMovieView())
		{
			RE::GFxValue width, height;
			if (view->GetVariable(&width, "Stage.width") && width.IsNumber())
			{
				stageWidth = static_cast<float>(width.GetNumber());
			}
			if (view->GetVariable(&height, "Stage.height") && height.IsNumber())
			{
				stageHeight = static_cast<float>(height.GetNumber());
			}
		}

		logger::info("Minimap stage: {}x{}", stageWidth, stageHeight);

		if (stageWidth <= 0.0F || stageHeight <= 0.0F)
		{
			logger::error("Could not read the Stage size; the minimap cannot be positioned");
		}
	}

	bool Minimap::StageToParent(float a_stageX, float a_stageY, float& a_outX, float& a_outY)
	{
		auto* view = displayObj.GetMovieView();
		if (!view)
		{
			logger::debug("StageToParent: displayObj has no movie view");

			return false;
		}

		// IUI::GFxObject::GetMember hides the two-argument RE version, so use the wrapper's
		// single-argument form.
		RE::GFxValue parent = displayObj.GetMember("_parent");
		if (!parent.IsDisplayObject())
		{
			logger::debug("StageToParent: displayObj's _parent is not a display object");

			return false;
		}

		// globalToLocal rewrites the point object in place. This mirrors the idiom the mod's
		// own ActionScript already uses in LocalMap.as InitMap, which converts the other way
		// with _parent.localToGlobal.
		IUI::GFxObject point(view);
		point.SetMember("x", RE::GFxValue{ static_cast<double>(a_stageX) });
		point.SetMember("y", RE::GFxValue{ static_cast<double>(a_stageY) });

		RE::GFxValue argument = point;
		if (!parent.Invoke("globalToLocal", nullptr, &argument, 1))
		{
			logger::debug("StageToParent: globalToLocal invocation failed");

			return false;
		}

		a_outX = static_cast<float>(point.GetMember("x").GetNumber());
		a_outY = static_cast<float>(point.GetMember("y").GetNumber());

		return true;
	}

	bool Minimap::GetArtBoundsInParent(float& a_left, float& a_top, float& a_right, float& a_bottom)
	{
		// IUI::GFxObject::GetMember hides the two-argument RE version, so use the wrapper's
		// single-argument form.
		RE::GFxValue parent = displayObj.GetMember("_parent");
		if (!parent.IsDisplayObject())
		{
			logger::debug("GetArtBoundsInParent: displayObj's _parent is not a display object");

			return false;
		}

		// getBounds() measures a clip's full render extent regardless of _visible - Flash does
		// not exclude hidden children from it. The Controls clip (the old hide-tip/buttons UI,
		// permanently hidden since 1.6.2 - see InitLocalMap()) is still a child of this tree,
		// so measuring the WHOLE clip's bounds folds in whatever space Controls was authored
		// to occupy, even though nothing of it is drawn. If Controls sits below and to the
		// left of the map artwork, as its old "hold to control" layout suggests, that alone
		// would explain corner-dependent offsets needed to compensate: a left anchor reading
		// artLeft from a box that extends further left than the visible map places the map
		// inset from the true edge, needing a negative correction to pull it back - and
		// likewise a positive one on the bottom, for the same reason in the other direction.
		//
		// Once localMap_ exists, BackgroundArtSquare/BackgroundArtCircle - whichever matches
		// the current shape - is measured instead. That clip is exactly the visible map frame,
		// with no Controls artwork anywhere inside it, so its bounds are not inflated the same
		// way. Before localMap_ exists (the constructor's very first call, before LocalMap has
		// even been constructed) there is nothing more precise to measure yet, so the whole
		// clip's bounds are used as an approximation for that one early call; the later re-apply
		// once localMap_ exists (see InitLocalMap() and pendingReapplyFrames) replaces it with
		// the precise measurement.
		RE::GFxValue bounds;
		bool measured = false;

		if (localMap_)
		{
			using Shape = LMU::PixelShaderProperty::Shape;
			const char* artName = shape == Shape::kRound ? "BackgroundArtCircle" : "BackgroundArtSquare";

			RE::GFxValue art;
			const bool haveArt = localMap_->root.GetMember(artName, &art) && art.IsDisplayObject();

			if (haveArt)
			{
				measured = art.Invoke("getBounds", &bounds, std::array<RE::GFxValue, 1>{ parent }) && bounds.IsObject();
			}

			if (!measured)
			{
				logger::debug("GetArtBoundsInParent: could not measure {} directly; falling back to whole-clip bounds", artName);
			}
		}

		if (!measured && !(displayObj.Invoke("getBounds", &bounds, parent) && bounds.IsObject()))
		{
			logger::debug("GetArtBoundsInParent: whole-clip getBounds also failed");

			return false;
		}

		if (!measured)
		{
			logger::debug("GetArtBoundsInParent: measured via whole-clip bounds fallback (localMap_ {})",
						  localMap_ ? "present" : "not yet available");
		}

		RE::GFxValue xMin, xMax, yMin, yMax;
		bounds.GetMember("xMin", &xMin);
		bounds.GetMember("xMax", &xMax);
		bounds.GetMember("yMin", &yMin);
		bounds.GetMember("yMax", &yMax);

		a_left = static_cast<float>(xMin.GetNumber());
		a_top = static_cast<float>(yMin.GetNumber());
		a_right = static_cast<float>(xMax.GetNumber());
		a_bottom = static_cast<float>(yMax.GetNumber());

		return a_right > a_left && a_bottom > a_top;
	}

	float Minimap::GetMaxScale() const
	{
		// A quarter of the screen means one quadrant: half its width and half its height.
		if (stageWidth <= 0.0F || stageHeight <= 0.0F || artWidthAtScaleOne <= 0.0F || artHeightAtScaleOne <= 0.0F)
		{
			return settings::display::kScaleSliderMax;
		}

		const float byWidth = stageWidth * 0.5F / artWidthAtScaleOne;
		const float byHeight = stageHeight * 0.5F / artHeightAtScaleOne;

		return std::clamp(std::min({ byWidth, byHeight, settings::display::kScaleSliderMax }),
						  settings::display::kScaleSliderMin, settings::display::kScaleSliderMax);
	}

	bool Minimap::ApplyDisplaySettingsOnce(float& a_outDeltaX, float& a_outDeltaY)
	{
		if (!displayObj.HasMember("Minimap") || stageWidth <= 0.0F || stageHeight <= 0.0F)
		{
			logger::debug("ApplyDisplaySettings: skipped, displayObj has Minimap member {}, stage {}x{}",
						  displayObj.HasMember("Minimap"), stageWidth, stageHeight);

			return true;
		}

		const float scale = std::clamp(settings::display::scale, settings::display::kScaleSliderMin, GetMaxScale());

		displayObj.SetMember("_xscale", baseXScale * scale);
		displayObj.SetMember("_yscale", baseYScale * scale);

		float artLeft = 0.0F, artTop = 0.0F, artRight = 0.0F, artBottom = 0.0F;
		if (!GetArtBoundsInParent(artLeft, artTop, artRight, artBottom))
		{
			// Rate-limited: this fires every frame of a 300-frame window while the artwork is
			// missing, and an unthrottled error there buries everything else in the log.
			if (++measureFailStreak == 1 || measureFailStreak % 120 == 0)
			{
				logger::error("Could not measure the minimap artwork; leaving it where it is (attempt {})",
							  measureFailStreak);
			}

			// Bail rather than report success. Returning true here left a_outDeltaX/Y at zero,
			// which the convergence loop read as "the position did not move" and treated as
			// settled - so a measurement that FAILED was indistinguishable from one that landed
			// perfectly. Right after the art is swapped in the clip can still be empty, so this
			// is a normal first case, and calling it settled is what killed the re-apply
			// window that exists to wait for exactly that (observed 2026-09-16).
			return false;
		}

		if (measureFailStreak > 0)
		{
			logger::info("minimap artwork measured after {} failed attempt(s)", measureFailStreak);
			measureFailStreak = 0;
		}

		// Remember how big the artwork is at scale 1, so the quarter-screen cap has something
		// real to work from rather than a value guessed before the map was attached.
		if (scale > 0.0F)
		{
			artWidthAtScaleOne = (artRight - artLeft) / scale;
			artHeightAtScaleOne = (artBottom - artTop) / scale;
		}

		using Anchor = settings::display::Anchor;
		const int corner = settings::display::AnchorIndex();
		const auto anchor = static_cast<Anchor>(corner);

		const bool atRight = anchor == Anchor::kTopRight || anchor == Anchor::kBottomRight;
		const bool atBottom = anchor == Anchor::kBottomLeft || anchor == Anchor::kBottomRight;

		// Each corner keeps its own nudge, so switching corners does not carry over the
		// adjustment made to a different one.
		const float offsetX = settings::display::offsetX[corner];
		const float offsetY = settings::display::offsetY[corner];

		// Where the artwork's chosen corner should end up, in stage pixels.
		const float wantStageX = (atRight ? stageWidth : 0.0F) + offsetX;
		const float wantStageY = (atBottom ? stageHeight : 0.0F) + offsetY;

		float wantX = 0.0F, wantY = 0.0F;
		if (!StageToParent(wantStageX, wantStageY, wantX, wantY))
		{
			logger::error("Could not reach the minimap's parent clip; leaving it where it is");

			return true;
		}

		// Move by the difference between where the chosen edge is and where it should be,
		// rather than computing an absolute _x. The registration point can sit anywhere
		// inside the artwork and this does not care where.
		const float currentX = static_cast<float>(displayObj.GetMember("_x").GetNumber());
		const float currentY = static_cast<float>(displayObj.GetMember("_y").GetNumber());

		// Deliberately not clamped to stay on screen any more. The offset is what the player
		// asked for, and clamping it here fought that choice on some corners for reasons that
		// were never fully pinned down (see PORT-NOTES.md). It also turned out to be
		// unnecessary: fScale is already capped, in GetMaxScale(), to whatever keeps the
		// artwork within a quarter of the screen, which is what actually stops the map from
		// growing large enough to need rescuing from going off screen. An offset large enough
		// to push a quarter-screen-sized map off screen is a choice, not a scale runaway, and
		// is left alone.
		const float newX = currentX + (wantX - (atRight ? artRight : artLeft));
		const float newY = currentY + (wantY - (atBottom ? artBottom : artTop));

		displayObj.SetMember("_x", newX);
		displayObj.SetMember("_y", newY);

		// How far this pass actually had to move the clip. Invoking InitMap below re-derives the
		// map extents and changes the artwork's measured bounds, so a single pass positions
		// against a measurement that is stale the moment it is used. The caller repeats until
		// this delta is negligible.
		a_outDeltaX = newX - currentX;
		a_outDeltaY = newY - currentY;

		// For the log line below only - StageToParent is not otherwise needed once the
		// clamp is gone, but knowing where the screen edges landed is still useful for
		// diagnosing anything that still looks wrong.
		float screenMinX = 0.0F, screenMinY = 0.0F, screenMaxX = 0.0F, screenMaxY = 0.0F;
		StageToParent(0.0F, 0.0F, screenMinX, screenMinY);
		StageToParent(stageWidth, stageHeight, screenMaxX, screenMaxY);

		// Publish the artwork rect in STAGE pixels for the pointer add-on (1.5.9). The anchored
		// corner sits at (wantStageX, wantStageY) by construction; the artwork's size in parent
		// pixels converts to stage pixels through the measured stage->parent factor.
		{
			const float ppsX = (stageWidth > 0.0F) ? (screenMaxX - screenMinX) / stageWidth : 1.0F;
			const float ppsY = (stageHeight > 0.0F) ? (screenMaxY - screenMinY) / stageHeight : 1.0F;
			const float wStage = (ppsX != 0.0F) ? (artRight - artLeft) / ppsX : 0.0F;
			const float hStage = (ppsY != 0.0F) ? (artBottom - artTop) / ppsY : 0.0F;
			StageRect r;
			r.left = atRight ? wantStageX - wStage : wantStageX;
			r.top = atBottom ? wantStageY - hStage : wantStageY;
			r.right = r.left + wStage;
			r.bottom = r.top + hStage;
			r.valid = wStage > 0.0F && hStage > 0.0F;
			// While HIDDEN the artwork measures smaller (103 vs 189 stage px in the 2026-08-30 capture) and
			// the published rect would shrink the pointer widget's disc to half the map. Keep the last rect
			// measured while SHOWN once there is one; only a never-shown session publishes a hidden measure.
			std::scoped_lock lock(stageRectLock);
			if (IsShown() || !stageRectFromShown) { stageRect = r; stageRectFromShown = IsShown(); }
			stageRectCorner = corner;
			stageRectStageW = stageWidth;
			stageRectStageH = stageHeight;
		}

		// The map extents the renderer uses are worked out once, by the ActionScript InitMap,
		// from the clip's geometry at that moment. Moving or rescaling the clip afterwards
		// leaves them stale, so ask for them again.
		if (localMap_)
		{
			localMap_->root.Invoke("InitMap");
		}

		logger::info("Display applied: anchor {}, offset ({}, {}), scale {} -> _x {}, _y {} "
					 "(art {},{} to {},{}, screen {},{} to {},{})",
					 settings::display::anchor, offsetX, offsetY,
					 scale, newX, newY, artLeft, artTop, artRight, artBottom,
					 screenMinX, screenMinY, screenMaxX, screenMaxY);

		return true;

	}

	// Runs ApplyDisplaySettingsOnce() until the position stops moving.
	//
	// One pass is not enough and never was. Each pass measures the artwork, positions the clip
	// from that measurement, then invokes InitMap to refresh the map extents - and InitMap
	// changes the artwork's geometry, so the measurement the position was derived from is
	// already stale. The next pass corrects by a smaller amount, and so on.
	//
	// the author and a second user on another machine both logged the same signature: the measured
	// art width climbing 102.7 -> 136.3 -> 153.1 -> 169.9 -> 186.7 before settling, with _x
	// walking ~9.2px each time. Because the passes were spread across separate frames and
	// events, that showed up in game as the minimap visibly growing and sliding after a load
	// rather than simply appearing where it belongs. Converging here, inside one call, makes
	// it a single invisible step.
	//
	// Bounded rather than looping until stable: if some future change makes this oscillate
	// instead of converge, a capped loop degrades to the old visible drift rather than hanging
	// the render thread.
	bool Minimap::ApplyDisplaySettings()
	{
		// Never re-entrant (1.7.6). Every caller is on the HUD movie's thread, but an Invoke inside the passes runs
		// ActionScript, and anything that ends up back here mid-apply would measure a clip that is half moved. Fold a
		// nested call into a request instead; the next Advance() applies the then-current values.
		if (displayApplyInProgress)
		{
			logger::debug("ApplyDisplaySettings: called while an apply is running; deferred to the next frame");
			displayApplyRequested.store(true);

			return false;
		}

		struct InProgress
		{
			bool& flag;
			explicit InProgress(bool& a_flag) : flag(a_flag) { flag = true; }
			~InProgress() { flag = false; }
		} inProgress{ displayApplyInProgress };

		lastDisplayApplyTicks.store(std::chrono::steady_clock::now().time_since_epoch().count());

		constexpr int kMaxPasses = 8;
		constexpr float kSettledPixels = 0.5F;

		int pass = 0;
		float deltaX = 0.0F, deltaY = 0.0F;

		for (; pass < kMaxPasses; ++pass)
		{
			deltaX = 0.0F;
			deltaY = 0.0F;

			if (!ApplyDisplaySettingsOnce(deltaX, deltaY))
			{
				// The pass bailed out - it has already logged why. Nothing to converge on, and
				// the caller must not mistake this for a settled position.
				return false;
			}

			if (std::abs(deltaX) < kSettledPixels && std::abs(deltaY) < kSettledPixels)
			{
				break;
			}
		}

		if (pass >= kMaxPasses)
		{
			logger::warn("ApplyDisplaySettings: position still moving after {} passes (last delta {}, {}); "
						 "leaving it here", kMaxPasses, deltaX, deltaY);
		}
		else
		{
			logger::debug("ApplyDisplaySettings: settled after {} pass(es)", pass + 1);
		}

		// Remember where this left the clip so Advance() can detect the artwork having stopped
		// changing size between calls, which is a different question from converging within one.
		lastAppliedX = static_cast<float>(displayObj.GetMember("_x").GetNumber());
		lastAppliedY = static_cast<float>(displayObj.GetMember("_y").GetNumber());

		ApplyTitlePosition();

		return true;
	}

	void Minimap::RequestDisplayApply()
	{
		displayRequestsSinceApply.fetch_add(1);
		displayApplyRequested.store(true);

		// The HUD normally advances every frame, menus open or not, and Advance() picks the request up. If it has not
		// advanced for a while (or never has), hand the request to ONE SKSE UI task: AddUITask runs inside the UI's own
		// message processing, the thread the HUD movie lives on - unlike AddTask, whose job runs beside it.
		const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
		const auto lastAdvance = lastAdvanceTicks.load();
		const auto stalledTicks = std::chrono::duration_cast<std::chrono::steady_clock::duration>(kHudStalledAfter).count();
		if (lastAdvance != 0 && now - lastAdvance < stalledTicks)
		{
			return;
		}

		if (displayApplyFallbackQueued.exchange(true))
		{
			return;   // one is already waiting; it reads the values current when it runs
		}

		if (auto* task = SKSE::GetTaskInterface())
		{
			logger::debug("RequestDisplayApply: the HUD has not advanced for {} ms; queued one UI task",
						  lastAdvance == 0 ? -1 : static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(
														  std::chrono::steady_clock::duration(now - lastAdvance)).count()));
			task->AddUITask([]() {
				if (auto* minimap = Minimap::GetSingleton())
				{
					minimap->displayApplyFallbackQueued.store(false);
					minimap->ServiceDisplayApplyRequest(true);
				}
			});
		}
		else
		{
			displayApplyFallbackQueued.store(false);
		}
	}

	void Minimap::ServiceDisplayApplyRequest(bool a_ignoreInterval)
	{
		if (!displayApplyRequested.load() || displayApplyInProgress)
		{
			return;
		}

		if (!a_ignoreInterval)
		{
			const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
			const auto intervalTicks = std::chrono::duration_cast<std::chrono::steady_clock::duration>(kDisplayApplyInterval).count();
			if (now - lastDisplayApplyTicks.load() < intervalTicks)
			{
				return;   // the flag stays up, so the final value is applied once the interval has passed
			}
		}

		// Clear BEFORE applying: a change made while the apply runs raises the flag again and is applied next time.
		displayApplyRequested.store(false);
		const std::uint32_t folded = displayRequestsSinceApply.exchange(0);

		ApplyDisplaySettings();

		logger::debug("Display apply served on the HUD thread ({} request(s) folded into it)", folded);
	}

	void Minimap::ApplyTitlePosition()
	{
		if (!localMap_)
		{
			return;
		}

		RE::GFxValue locationName, clearedHint, mapHolder;
		if (!localMap_->root.GetMember("LocationName", &locationName) || !locationName.IsDisplayObject() ||
			!localMap_->root.GetMember("ClearedHint", &clearedHint) || !clearedHint.IsDisplayObject() ||
			!localMap_->root.GetMember("LocalMapHolder", &mapHolder) || !mapHolder.IsDisplayObject())
		{
			logger::error("Could not reach LocationName/ClearedHint/LocalMapHolder; leaving the title where it is");

			return;
		}

		const auto getNum = [](RE::GFxValue& a_obj, const char* a_member) {
			RE::GFxValue value;
			a_obj.GetMember(a_member, &value);
			return static_cast<float>(value.GetNumber());
		};

		const float mapTop = getNum(mapHolder, "_y");
		const float mapBottom = mapTop + getNum(mapHolder, "_height");

		const float nameY = getNum(locationName, "_y");
		const float hintY = getNum(clearedHint, "_y");

		if (!hasTitleGeometry)
		{
			const float nameBottom = nameY + getNum(locationName, "_height");
			const float hintBottom = hintY + getNum(clearedHint, "_height");

			const float groupTop = std::min(nameY, hintY);
			const float groupBottom = std::max(nameBottom, hintBottom);

			titleGroupHeight = groupBottom - groupTop;
			titleNameOffset = nameY - groupTop;
			titleHintOffset = hintY - groupTop;

			// Whichever edge the title started nearer to is the gap it was authored with; the
			// same magnitude is used on the other edge when the group is later moved there.
			titleGap = std::min(std::abs(groupTop - mapBottom), std::abs(mapTop - groupBottom));

			hasTitleGeometry = true;

			logger::info("Title layout: gap {}, group height {}, name offset {}, hint offset {}",
						 titleGap, titleGroupHeight, titleNameOffset, titleHintOffset);
		}

		using Anchor = settings::display::Anchor;
		const auto anchor = static_cast<Anchor>(settings::display::AnchorIndex());
		const bool atBottom = anchor == Anchor::kBottomLeft || anchor == Anchor::kBottomRight;

		// Anchored to the top of the screen, the title goes below the map, out of the way of
		// the screen edge the map itself is pushed against; anchored to the bottom, above it.
		const float groupTop = atBottom ? mapTop - titleGap - titleGroupHeight : mapBottom + titleGap;

		locationName.SetMember("_y", groupTop + titleNameOffset);
		clearedHint.SetMember("_y", groupTop + titleHintOffset);
	}

	void Minimap::ApplyShapeSetting()
	{
		const Shape newShape = static_cast<Shape>(settings::display::shape);

		if (newShape == shape)
		{
			return;
		}

		shape = newShape;

		if (!localMap_)
		{
			return;
		}

		// The AS2 SetShape duplicates the chosen background art into a clip called
		// "backgroundArtMask", hands that to VisionCone.setMask, and hides the other shape's
		// art. It was written to run once. Run twice it leaves two problems behind:
		//
		//  - the previous duplicate is still on the display list, and once setMask has moved
		//    on to the new one it stops being a mask and starts being drawn, so the old shape
		//    reappears alongside the new one;
		//  - the art for the shape being switched *to* was hidden by the previous call, and
		//    SetShape only ever hides the alternative, never re-shows the chosen one, so the
		//    duplicate it takes as the new mask is invisible.
		//
		// Clearing the stale duplicate and un-hiding both arts first puts the clip back in the
		// state SetShape expects to find.
		RE::GFxValue staleMask;
		if (localMap_->root.GetMember("backgroundArtMask", &staleMask) && staleMask.IsDisplayObject())
		{
			staleMask.Invoke("removeMovieClip");
		}

		for (const char* artName : { "BackgroundArtSquare", "BackgroundArtCircle" })
		{
			RE::GFxValue art;
			if (localMap_->root.GetMember(artName, &art) && art.IsDisplayObject())
			{
				art.SetMember("_visible", RE::GFxValue{ true });
			}
		}

		localMap_->root.Invoke("SetShape", std::array<RE::GFxValue, 1>{ static_cast<std::uint32_t>(shape) });

		BumpContentEpoch(perf::EpochCause::kSettings);

		logger::debug("Shape set to {}", shape == Shape::kRound ? "round" : "squared");
	}

	RE::Setting* Minimap::GetHUDOpacitySetting()
	{
		// Resolved once. A null result is cached too - if it is not there on the first look it
		// will not appear later, and re-scanning every frame would be wasteful.
		static bool resolved = false;
		static RE::Setting* setting = nullptr;

		if (resolved)
		{
			return setting;
		}

		resolved = true;

		auto* prefs = RE::INIPrefSettingCollection::GetSingleton();
		auto* ini = RE::INISettingCollection::GetSingleton();

		// SkyrimPrefs.ini keeps fHUDOpacity under [MAIN] on this machine, but the engine's own
		// registered name for it is what GetSetting matches, and that has not proven to be the
		// same thing. Try what it plausibly is, in both collections.
		// Confirmed in game 2026-08-25: the engine registers this with no section suffix at all,
		// as plain "fHUDOpacity", even though SkyrimPrefs.ini files it under [MAIN]. The section
		// in the file is not part of the name GetSetting matches. Both earlier guesses -
		// ":Display" (1.1.8-1.2.2) and ":MAIN" (1.2.3-1.2.6) - were therefore wrong, and each
		// silently fell back to fully opaque. The known-correct name goes first; the rest stay as
		// fallbacks in case another runtime or a mod registers it differently.
		constexpr const char* kCandidates[] = {
			"fHUDOpacity",
			"fHUDOpacity:MAIN",
			"fHUDOpacity:Interface",
			"fHUDOpacity:Display",
		};

		for (const char* name : kCandidates)
		{
			if (prefs)
			{
				if (RE::Setting* found = prefs->GetSetting(name))
				{
					logger::info("HUD Opacity setting resolved as \"{}\" in SkyrimPrefs.ini", name);
					setting = found;

					return setting;
				}
			}

			if (ini)
			{
				if (RE::Setting* found = ini->GetSetting(name))
				{
					logger::info("HUD Opacity setting resolved as \"{}\" in Skyrim.ini", name);
					setting = found;

					return setting;
				}
			}
		}

		// Nothing matched. Rather than guess a fifth name next time, report what the engine
		// actually has, so the real name is in the log.
		int reported = 0;

		auto dump = [&](RE::INISettingCollection* a_collection, const char* a_which) {
			if (!a_collection)
			{
				return;
			}

			for (RE::Setting* candidate : a_collection->settings)
			{
#if RUNTIME_LINE == 17
				// CommonLibSSE-NG 7.2 makes Setting::name private; GetName() returns "" where the name is null.
				if (!candidate || candidate->GetName()[0] == '\0')
				{
					continue;
				}

				if (std::string_view(candidate->GetName()).find("HUDOpacity") != std::string_view::npos)
				{
					logger::warn("HUD Opacity: {} has a setting named \"{}\" - none of the names tried matched it",
								 a_which, candidate->GetName());
#else
				if (!candidate || !candidate->name)
				{
					continue;
				}

				if (std::string_view(candidate->name).find("HUDOpacity") != std::string_view::npos)
				{
					logger::warn("HUD Opacity: {} has a setting named \"{}\" - none of the names tried matched it",
								 a_which, candidate->name);
#endif
					++reported;
				}
			}
		};

		dump(prefs, "SkyrimPrefs.ini");
		dump(ini, "Skyrim.ini");

		if (reported == 0)
		{
			logger::warn("HUD Opacity: no setting containing \"HUDOpacity\" exists in either collection; the minimap background will stay fully opaque");
		}

		return nullptr;
	}

	void Minimap::ApplyBackgroundOpacity()
	{
		// Called every Advance() while visible - only log when the resolved alpha actually
		// changes since last frame, not on every call, or Debug mode would fill the log with
		// nothing but this line.
		static float lastLoggedAlpha = -1.0F;

		if (!localMap_)
		{
			return;
		}

		const char* artName = shape == Shape::kRound ? "BackgroundArtCircle" : "BackgroundArtSquare";

		RE::GFxValue art;
		if (!localMap_->root.GetMember(artName, &art) || !art.IsDisplayObject())
		{
			return;
		}

		// Falls back to fully opaque (matches this clip's pre-1.6.8 behavior) if the engine
		// setting couldn't be found, rather than crashing on a null read - see the comment on
		// hudOpacitySetting in MiniMap.h for why this check exists at all.
		float hudOpacity = 1.0F;
		RE::Setting* hudOpacitySetting = GetHUDOpacitySetting();
		if (hudOpacitySetting)
		{
			hudOpacity = hudOpacitySetting->data.f;
		}
		else
		{
			static bool warnedMissingSetting = false;
			if (!warnedMissingSetting)
			{
				logger::warn("HUD Opacity setting could not be resolved; "
							 "the minimap background will stay fully opaque regardless of the HUD Opacity slider");
				warnedMissingSetting = true;
			}
		}

		const double alpha = std::clamp(hudOpacity, 0.0F, 1.0F) * 100.0;

		RE::GFxValue::DisplayInfo displayInfo;
		art.GetDisplayInfo(&displayInfo);
		displayInfo.SetAlpha(alpha);
		art.SetDisplayInfo(displayInfo);

		if (static_cast<float>(alpha) != lastLoggedAlpha)
		{
			logger::debug("Background opacity applied: fHUDOpacity {} -> alpha {} on {}", hudOpacity, alpha, artName);

			lastLoggedAlpha = static_cast<float>(alpha);
		}

	}

	void Minimap::SetMapZoom(float a_zoom)
	{
		if (!cameraContext || !cameraContext->defaultState)
		{
			logger::debug("SetMapZoom({}): ignored, camera context {} available", a_zoom, cameraContext ? "has no default state" : "not");

			return;
		}

		const float delta = a_zoom - cameraContext->defaultState->zoom;

		// Steer the absolute value through zoomInput, which is the same channel the pan/zoom
		// controls use, so the camera applies its own limits rather than us guessing at them.
		cameraContext->zoomInput += delta;

		logger::debug("SetMapZoom: requested {}, current {}, zoomInput += {}", a_zoom, cameraContext->defaultState->zoom, delta);
	}

	void Minimap::ToggleZoomPreset()
	{
		if (!cameraContext)
		{
			logger::debug("ToggleZoomPreset: ignored, no camera context yet");


			return;
		}

		if (!cameraContext->defaultState)
		{
			logger::debug("ToggleZoomPreset: ignored, camera context has no default state yet");


			return;
		}

		// Alternates deterministically rather than jumping to "whichever preset the camera is
		// currently further from": if the player has scrolled the map to a third value between
		// the two, distance-based picking can toggle back and forth between the same target,
		// or pick one arbitrarily depending on which side of the midpoint they landed on. A
		// remembered on/off state means a tap always does what it did last time.
		zoomedIn = !zoomedIn;

		const float target = zoomedIn ? settings::controls::zoomZoomedIn : settings::controls::zoomDefault;

		logger::info("Zoom toggle: camera reports {}, targeting {} ({})",
					 cameraContext->defaultState->zoom, target, zoomedIn ? "zoomed in" : "default");


		SetMapZoom(target);
	}

	void Minimap::SetLocalMapExtents(const RE::FxDelegateArgs& a_delegateArgs)
	{
		float localLeft = a_delegateArgs[0].GetNumber();
		float localTop = a_delegateArgs[1].GetNumber();
		float localRight = a_delegateArgs[2].GetNumber();
		float localBottom = a_delegateArgs[3].GetNumber();

		float identityMat2D[2][3] = { { 1.0F, 0.0F, 0.0F }, { 0.0F, 1.0F, 0.0F } };

		RE::GPointF localTopLeft{ localLeft, localTop };
		localMap->topLeft = view->TranslateToScreen(localTopLeft, identityMat2D);

		RE::GPointF localBottomRight{ localRight, localBottom };
		localMap->bottomRight = view->TranslateToScreen(localBottomRight, identityMat2D);

		float aspectRatio = (localMap->bottomRight.x - localMap->topLeft.x) / (localMap->bottomRight.y - localMap->topLeft.y);

		// THE MINIMUM FRUSTUM MUST NOT BE LARGER THAN THE AREA IT IS FRAMING.
		//
		// minFrustumHalfHeight is a FLOOR on how far the local-map camera can zoom in, and until
		// 1.6.6 nothing here ever set it - only the width was scaled from it. Whatever the engine
		// last left there stood, which in practice is about 1125 units (2250 across).
		//
		// In an exterior that is smaller than the loaded area, so it never bites. In an INTERIOR it
		// usually is not: AuroraSake's report (Nexus, 2026-09-15) logged Redwater Den with local
		// extents spanning ~193 units against `minFrustumHalf 1125x1125` - a room framed by a view
		// more than ten times its width. The picture cannot match the extents it is fitted to, which
		// is what he described as a "mangled/scaled/skewed" map, and why opening the map menu fixed
		// it until the next world change: that menu builds its own camera with its own bounds.
		//
		// So clamp the floor DOWN to the loaded area when the area is the smaller of the two. This
		// cannot affect exteriors, where the loaded grid is far larger than the floor already.
		if (RE::TES* tes = RE::TES::GetSingleton())
		{
			const RE::LoadedAreaBound* bound = tes->GetRuntimeData2().loadedAreaBound;
			if (bound)
			{
#if RUNTIME_LINE == 17
				// Line 1's copy names LoadedAreaBound+0x78 maxExtent and +0x84 minExtent; 7.2 names the same two points
				// boundsMin (+0x78) and boundsMax (+0x84). Read by OFFSET, exactly as line 1 does.
				static_assert(offsetof(RE::LoadedAreaBound, boundsMin) == 0x78 && offsetof(RE::LoadedAreaBound, boundsMax) == 0x84);
				const float areaHalfHeight = (bound->boundsMin.y - bound->boundsMax.y) * 0.5F;
#else
				const float areaHalfHeight = (bound->maxExtent.y - bound->minExtent.y) * 0.5F;
#endif
				const float currentHalfHeight = cameraContext->defaultState->minFrustumHalfHeight;

				// > 1 unit guards a bound that is not built yet (both extents zero); only ever
				// shrinks, so a large area keeps whatever the engine chose.
				if (areaHalfHeight > 1.0F && areaHalfHeight < currentHalfHeight)
				{
					logger::debug("Frustum floor {} is larger than the loaded area ({} half-height); clamping to the area",
								  currentHalfHeight, areaHalfHeight);
					cameraContext->defaultState->minFrustumHalfHeight = areaHalfHeight;
				}
			}
		}

		cameraContext->defaultState->minFrustumHalfWidth = aspectRatio * cameraContext->defaultState->minFrustumHalfHeight;

		minCamFrustumHalfWidth = cameraContext->defaultState->minFrustumHalfWidth;
		minCamFrustumHalfHeight = cameraContext->defaultState->minFrustumHalfHeight;

		logger::debug("SetLocalMapExtents: local ({},{})-({},{}) -> screen ({},{})-({},{}), aspect {}, minFrustumHalf {}x{}",
					  localLeft, localTop, localRight, localBottom,
					  localMap->topLeft.x, localMap->topLeft.y, localMap->bottomRight.x, localMap->bottomRight.y,
					  aspectRatio, minCamFrustumHalfWidth, minCamFrustumHalfHeight);

		BumpContentEpoch(perf::EpochCause::kDisplay);   // the frame the picture is fitted to moved
	}

	namespace
	{
		// Advance runs every frame, so where the title came from is logged only when it CHANGES - the source, the text or
		// the cleared state - per CLAUDE.md rule 14. One state for all three sources, so moving from a location to open
		// worldspace (or back) still logs once. The worldspace branch was ungated: 92,389 identical lines in a 30-minute
		// session at uLogLevel=0 (log audit 2026-10-24).
		void LogTitleOnChange(const char* a_source, std::string_view a_title, int a_cleared)
		{
			static std::string lastSource;
			static std::string lastTitle;
			static int lastCleared = -2;
			if (lastSource == a_source && lastTitle == a_title && lastCleared == a_cleared) { return; }
			lastSource = a_source;
			lastTitle = a_title;
			lastCleared = a_cleared;
			if (a_cleared < 0)
			{
				logger::debug("Advance: title from {} \"{}\"", a_source, a_title);
			}
			else
			{
				logger::debug("Advance: title from {} \"{}\", everCleared {}", a_source, a_title, a_cleared != 0);
			}
		}
	}

	void Minimap::Advance()
	{
		// Re-apply until the position stops moving, rather than for a fixed number of frames.
		//
		// The artwork keeps resizing for the first few seconds after a load - the map texture
		// arrives, InitMap re-derives the extents - and each re-apply aligns whatever it measures
		// at that moment, moving the clip roughly 9.3 units. How many re-applies that takes is not
		// fixed, so the old countdown of 6 was a guess that was sometimes one short, leaving the
		// minimap ~9 units off with its frame past the screen edge. ApplyDisplaySettings()
		// converges within a single call; this converges across calls, which is the other half of
		// the same problem and the half 1.2.5 did not fix.
		const auto advanceTicks = std::chrono::steady_clock::now().time_since_epoch().count();
		const auto previousAdvanceTicks = lastAdvanceTicks.exchange(advanceTicks);

		// The first Show() after a hidden load (1.8.1): the window below settled on what the artwork measures while
		// hidden, about half its shown size, so a corner anchored from that puts the shown map past the screen edge.
		if (displayRearmRequested.exchange(false))
		{
			pendingReapplyFrames = kPendingReapplyFrames;
			displayStableMs = 0.0F;
		}

		// Settings-page changes (RequestDisplayApply) are applied here, on the HUD movie's own thread, coalesced to one
		// apply per kDisplayApplyInterval with the latest values (1.7.6). While the start-up window below is open it
		// re-applies every frame with the current values anyway, so a request is simply absorbed by it.
		if (pendingReapplyFrames > 0)
		{
			displayApplyRequested.store(false);
			displayRequestsSinceApply.store(0);
		}
		else
		{
			ServiceDisplayApplyRequest(false);
		}

		if (pendingReapplyFrames > 0)
		{
			--pendingReapplyFrames;

			const float beforeX = lastAppliedX;
			const float beforeY = lastAppliedY;

			if (!ApplyDisplaySettings())
			{
				// Could not measure yet - the artwork has not arrived. That is the whole reason
				// this window exists, so keep it open instead of counting a quiet frame.
				displayStableMs = 0.0F;

				// Do NOT return here. 1.6.9 did, and that skipped the never-settled warning
				// below, so a window that burned all 300 frames failing to measure said nothing
				// at all - observed 2026-09-16, when a swap failed 300/300 times in silence and
				// the only clue was the raw error count. A window that gives up must say so.
				if (pendingReapplyFrames == 0)
				{
					logger::warn("Display never settled within {} re-applies: the artwork could not be "
								 "measured at all ({} consecutive failures). Left at _x {}, _y {}",
								 kPendingReapplyFrames, measureFailStreak, lastAppliedX, lastAppliedY);
				}

				return;
			}

			constexpr float kStillPixels = 0.5F;

			if (std::abs(lastAppliedX - beforeX) < kStillPixels && std::abs(lastAppliedY - beforeY) < kStillPixels)
			{
				// Time, not frames (1.8.1). The fade-in grows the artwork in steps about 50 ms apart, so at 125 fps three
				// quiet frames fit between two steps and the window closed mid-fade. One long frame counts for
				// kStableFrameCapMs at most: the movie did not advance through it either.
				const std::chrono::steady_clock::duration frameTime{ advanceTicks - previousAdvanceTicks };
				displayStableMs += std::min(std::chrono::duration<float, std::milli>(frameTime).count(), kStableFrameCapMs);

				if (displayStableMs >= kRequiredStableMs)
				{
					logger::info("Display settled at _x {}, _y {} after {} re-applies", lastAppliedX, lastAppliedY,
								 kPendingReapplyFrames - pendingReapplyFrames);
					pendingReapplyFrames = 0;
				}
			}
			else
			{
				// Still moving - restart the run of quiet frames.
				displayStableMs = 0.0F;
			}

			if (pendingReapplyFrames == 0 && displayStableMs < kRequiredStableMs)
			{
				logger::warn("Display never settled within {} re-applies; left at _x {}, _y {}",
							 kPendingReapplyFrames, lastAppliedX, lastAppliedY);
			}
		}

		// Re-assert our own visibility, but only until it has stuck once.
		//
		// Something clears displayObj's _visible a few times while the HUD settles - on both SE
		// and AE, as it turns out. AE lost that race consistently and the minimap was never drawn;
		// SE happened to win it, which is why it only ever showed up as an AE bug.
		//
		// 1.3.2 re-asserted unconditionally whenever the mod thought it should be shown, and that
		// was wrong: opening the world map or local map hides the HUD, and the minimap sat on top
		// of them refusing to go away. Anything else that hides the HUD would have been overridden
		// the same way. The mod has no business fighting that.
		//
		// So this is bounded to the startup race and nothing else. The moment the gate is observed
		// open, re-asserting stops permanently and visibility belongs to the game and to whatever
		// else manages the HUD - which is the behaviour Skyrim SE had all along.
		//
		// 1.3.8 adds a DEADLINE, because "until it sticks" is not actually bounded. ImmersiveHUD
		// writes _visible on the very object IsVisible() reads, and its shipped default
		// (bStartVisible = 0) holds the minimap hidden until the player presses the toggle key. With
		// no deadline the gate never opens, so this re-asserted every frame and the two wrote
		// opposite values indefinitely. That is precisely the bug Minimap.as fixed for itself in
		// 1.3.2 and the C++ side kept.
		//
		// The startup race resolves in two or three frames. If it has not resolved in this many,
		// something else owns visibility on purpose - and the right answer is to let it.
		constexpr std::uint32_t kMaxReassertFrames = 600;

		if (!visibilitySettled && visibilityReassertCount >= kMaxReassertFrames)
		{
			visibilitySettled = true;
			logger::info("Visibility never settled after {} re-assertions - something else is managing "
						 "this element deliberately (ImmersiveHUD and similar HUD managers do). Standing "
						 "down and leaving visibility to it.", visibilityReassertCount);
		}

		if (!visibilitySettled)
		{
			// Settle only once the gate has held open for a while - not on the first frame it
			// happens to be true.
			//
			// A single observation was far too eager. The log showed the gate open at
			// 20:30:04.672, settled at .694, and something closed it again at .926 - 232ms later,
			// by which point this had already stood down permanently. Reverting the ActionScript
			// to its last known-good copy changed nothing, which ruled the SWF out and left this.
			if (IsVisible() && IsShown())
			{
				++visibilityStableFrames;

				if (visibilityStableFrames >= kVisibilityStableFrames)
				{
					visibilitySettled = true;
					logger::info("Visibility settled after {} re-assertion(s) and {} stable frames; leaving it to the game from here",
								 visibilityReassertCount, visibilityStableFrames);
				}
			}
			else if (IsShown() && !IsVisible())
			{
				// Closed again - the run of stability is broken, so start counting over.
				visibilityStableFrames = 0;
				++visibilityReassertCount;
				SetDisplayObjectVisible(true);

				if (visibilityReassertCount <= 3)
				{
					logger::info("Visibility re-asserted during startup (occurrence {})", visibilityReassertCount);
				}
				else if (visibilityReassertCount == kMaxReassertFrames / 2)
				{
					logger::info("Visibility re-asserted {} times without settling; if this reaches {} the "
								 "mod will stand down and leave visibility alone",
								 visibilityReassertCount, kMaxReassertFrames);
				}
			}
		}
		// ---- AE diagnostic ------------------------------------------------------------------
		// A reporter on Anniversary Edition 1.6.1170 sees no minimap at all while its settings
		// menu works normally. Their log showed this block never executing once in a session -
		// zero background-opacity applications, zero scaleform refreshes - which explains the
		// symptom exactly, since nothing below here runs and nothing above it checks visibility.
		//
		// Which half of the condition is false is not known, so report them separately rather
		// than guessing. Transition-gated (rule 14): this runs every frame, so it logs only when
		// the picture actually changes.
		{
			// Trimmed in 1.4.8 for frame cost. This ran four Scaleform probes every single frame
			// just to notice a change: IsVisible(), IsDisplayObject() and GetDisplayInfo() all
			// cross the C++/ActionScript boundary, and IsVisible() already calls GetDisplayInfo
			// internally - so two of them were duplicating work the first had just done.
			//
			// The cheap pair is enough to detect a transition. The expensive detail that made
			// this diagnostic worth having - whether displayObj still resolves, whether its
			// display info can be read - is only gathered WHEN something actually changes, which
			// is now a couple of dozen times a session rather than sixty times a second.
			const bool visible = IsVisible();
			const bool shown = IsShown();

			// One cheap snapshot per frame for "dragonseyeminimap.status". Deliberately placed
			// here so it REUSES the visible/shown pair this block already paid for rather than
			// probing Scaleform again, and so it runs on every frame regardless of what the work
			// below decides to skip. GetMapZoom() is two pointer dereferences.
			//
			// This is the only way the tool can report live visibility and zoom at all: its
			// handler runs on devbench's listener thread, where touching Scaleform or the camera
			// would be a data race.

			const auto state = std::make_tuple(visible, shown);
			static std::optional<std::remove_const_t<decltype(state)>> lastLogged;

			if (!lastLogged || *lastLogged != state)
			{
				lastLogged = state;

				// Only now, on an actual change, pay for the detail.
				const bool haveLocalMap = localMap_ != nullptr;
				const bool enabled = haveLocalMap && localMap_->enabled;
				const bool displayIsObject = displayObj.IsDisplayObject();

				RE::GFxValue::DisplayInfo info;
				const bool gotInfo = displayObj.GetDisplayInfo(&info);

				logger::info("Visibility gate: IsVisible={} IsShown={} | localMap_={} enabled={} displayObj.IsDisplayObject={} GetDisplayInfo={}",
							 visible, shown, haveLocalMap, enabled, displayIsObject, gotInfo);

				if (!visible || !shown)
				{
					// Debug, not warn. This described a real fault when it was written in the AE
					// diagnostic build - the gate was stuck closed and the minimap was never drawn.
					// Since 1.3.3 it describes normal startup: the gate closes a few times while the
					// HUD settles and the re-assert reopens it. Left at warn it fires on every single
					// launch, which trains anyone reading a log - or a log watcher - to ignore the one
					// severity that should mean something.
					logger::debug("Visibility gate closed this frame - normal during startup while the HUD settles; the re-assert below reopens it. IsVisible() reads displayObj's own _visible, IsShown() reads localMap_->enabled, which Show() sets on root - a different object.");
				}
			}
		}
		// ---- end AE diagnostic --------------------------------------------------------------

		if (IsVisible() && IsShown())
		{
			ApplyBackgroundOpacity();

			RE::GFxValue updateScaleform = displayObj.GetMember("updateScaleform");

			// Clearing the flag is the correct thing to do - SetBoolean() on the value GetMember()
			// returns writes to a local copy and never reaches the ActionScript object, so before
			// 1.2.8 it was never cleared at all.
			//
			// But it must NOT gate the work below. 1.2.8 cleared the flag correctly and moved this
			// whole block behind it, which dropped it from ~19,000 executions a session to exactly
			// one - and every marker, the player rotation arrow and the vision cone stopped updating,
			// because all of that is per-frame work that only ever ran at all thanks to the flag
			// never being cleared. The accident was load-bearing. Confirmed in game by the author: markers
			// vanished on 1.2.8 having worked on 1.2.6.
			if (updateScaleform.GetBool())
			{
				displayObj.SetMember("updateScaleform", RE::GFxValue{ false });
				logger::debug("Advance: updateScaleform flag was set; cleared it");
			}

			// Per-frame from here: actors move in and out of range, the player turns, the camera
			// rotates. A bare scope, so the body below keeps its existing indentation.
			{

				std::array<RE::GFxValue, 2> title;

				RE::PlayerCharacter* player = RE::PlayerCharacter::GetSingleton();
				float playerCameraRotation = RE::PlayerCamera::GetSingleton()->GetRuntimeData2().yaw;

				float cellNorthRotation = 0.0F;

				if (RE::TESObjectCELL* parentCell = player->parentCell)
				{
					cellNorthRotation = -parentCell->GetNorthRotation();

					liveNorthRotation = settings::controls::followPlayerCameraRotation ? playerCameraRotation : cellNorthRotation;
					cameraContext->SetNorthRotation(liveNorthRotation);
					cameraContext->zRotation = 0.0F;

					if (parentCell->IsInteriorCell())
					{
						title[0] = parentCell->GetFullName();

						// Per-frame path - logged only on change (1.7.5 test 280b: 243 -> 5057 identical lines in 60 s indoors).
						LogTitleOnChange("interior cell", title[0].GetString() ? title[0].GetString() : "", -1);
					}
					else if (RE::BGSLocation* location = parentCell->GetLocation())
					{
						title[0] = location->GetFullName();

						if (location->everCleared)
						{
							// Falls back to leaving title[1] unset (same as the interior-cell and
							// worldspace branches above, which never set it at all) if the game
							// setting couldn't be found, rather than crashing on a null read - see
							// the comment on clearedStrSetting in MiniMap.h.
							if (clearedStrSetting)
							{
								title[1] = clearedStrSetting->data.s;
							}
							else
							{
								static bool warnedMissingClearedStr = false;
								if (!warnedMissingClearedStr)
								{
									logger::warn("Game setting \"sCleared\" was not found; the cleared-location suffix will be omitted from the title");
									warnedMissingClearedStr = true;
								}
							}
						}

						// Per-frame path - logged only on change (ungated, 18,989 identical lines in one session).
						LogTitleOnChange("location", title[0].GetString() ? title[0].GetString() : "", location->everCleared ? 1 : 0);
					}
					else
					{
						RE::TESWorldSpace* worldSpace = player->GetWorldspace();
						title[0] = worldSpace->GetFullName();

						LogTitleOnChange("worldspace", title[0].GetString() ? title[0].GetString() : "", -1);
					}
				}
				else
				{
					LogTitleOnChange("nothing - the player has no parentCell; title left unset", "", -1);
				}

				// Blank the title rather than skipping the call: SetTitle is what the SWF uses to
				// clear the previous location too, so skipping it would freeze whatever text was
				// last shown on screen.
				if (!settings::display::showLocationName)
				{
					std::array<RE::GFxValue, 2> blank{};
					blank[0] = "";
					localMap_->root.Invoke("SetTitle", nullptr, blank);
				}
				else
				{
					localMap_->root.Invoke("SetTitle", nullptr, title);
				}
				
				// The markers below are placed by the engine from the local-map camera, so the
				// camera has to hold THIS frame's position and rotation before they are placed.
				// It used to be updated later in the frame, in PreRender, which left the marker
				// layer running exactly one frame behind the picture under it: invisible at
				// walking pace, plainly visible when spinning on the spot, where the markers
				// detach from the map and snap back into place when the turn stops (author
				// report, 2026-09-02).
				//
				// NOT WHILE THE WORLD IS LOADING (1.7.3, AuroraSake, 2026-09-23: a rare CTD "during map
				// load" in Advance, at the UpdateCamera / PopulateData calls). The redraw has been held
				// through loads since 1.6.x, but this block kept running every frame: the camera reads the
				// game's loaded-area bound and PopulateData walks the markers of cells that are being
				// attached and detached. The same two tests the redraw uses decide it here - a loading
				// screen is up, or WorldIsSteady() (read-only) finds a cell still attaching - and the
				// markers simply keep last frame's positions until the world is whole again.
				const char* notSteady = nullptr;
				RE::UI* ui = RE::UI::GetSingleton();
				const bool loading = ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME);
				const bool markersSafe = !loading && WorldIsSteady(notSteady);
				static bool s_lastMarkersSafe = true;
				// 1.7.5: YouAreHereMarker is built by the movie's CreateMarkers; until that has run once, missing it is
				// the normal start-up state, not a fault (it warned ~3 s before the first CreateMarkers, 2026-10-23).
				static bool s_markersCreated = false;
				if (markersSafe != s_lastMarkersSafe)
				{
					if (markersSafe) { logger::debug("Advance: world steady again; camera and markers update"); }
					else { logger::debug("Advance: holding the camera and marker update ({})", loading ? "a loading screen is up" : (notSteady ? notSteady : "?")); }
					s_lastMarkersSafe = markersSafe;
				}

				if (markersSafe && UpdateCamera())
				{
					// Per frame always, reused picture or not: the markers are their own Scaleform layer.
					const perf::ScopedTimer markerTimer{ perf::Section::kMarkers };

					localMap->PopulateData();

					// Re-resolves IconDisplay if the one-shot lookup in InitLocalMap() was too early.
					if (EnsureIconDisplay())
					{
						EnsureExtraIconTypes();

						// 1.9.1 (Knight574789, Nexus, 1.8.1 and 1.9.0 CTDs inside this call): build the marker
						// clips only when the set they are built from changed, not every frame. See MarkerSetChanged().
						if (MarkerSetChanged())
						{
							// Not gated on HasMember: whether GFx's HasMember sees a class-prototype method has never
							// been observed in this movie, and a false "no" would remove every marker. Invoke itself
							// returns false when the method cannot be called - that is the answer the object gives.
							if (localMap_->iconDisplay.Invoke("CreateMarkers"))
							{
								markerCreates_.fetch_add(1, std::memory_order_relaxed);
								s_markersCreated = true;
								TintExtraMarkers();
							}
							else
							{
								static bool warnedNoCreate = false;
								if (!warnedNoCreate)
								{
									warnedNoCreate = true;
									logger::warn("Advance: IconDisplay.CreateMarkers could not be called - the Minimap.swf in use may not be this version's; minimap markers will not be drawn");
								}
								forceMarkerRebuild_ = true;	 // try again next frame rather than believe a build that never ran
							}
						}
						else
						{
							markerCreateSkips_.fetch_add(1, std::memory_order_relaxed);
						}
					}

					localMap->RefreshMarkers();
				}

				if (settings::controls::followPlayerCameraRotation)
				{
					RE::GFxValue youAreHereMarker;
					if (EnsureIconDisplay() &&
						localMap_->iconDisplay.GetMember("YouAreHereMarker", &youAreHereMarker) && youAreHereMarker.IsDisplayObject())
					{
						float playerToCamAngle = player->GetAngleZ() - playerCameraRotation;
						float playerToCamAngleDeg = playerToCamAngle * 180 * std::numbers::inv_pi;

						RE::GFxValue::DisplayInfo youAreHereMarkerDisplayInfo;
						youAreHereMarker.GetDisplayInfo(&youAreHereMarkerDisplayInfo);
						youAreHereMarkerDisplayInfo.SetRotation(playerToCamAngleDeg);
						youAreHereMarker.SetDisplayInfo(youAreHereMarkerDisplayInfo);
					}
					else
					{
						static bool warnedMissingYouAreHereMarker = false;
						if (s_markersCreated && !warnedMissingYouAreHereMarker)
						{
							logger::warn("Advance: could not reach YouAreHereMarker; player rotation marker will not be updated");
							warnedMissingYouAreHereMarker = true;
						}
					}
				}
				else
				{
					RE::GFxValue visionCone;
					if (localMap_->root.GetMember("VisionCone", &visionCone) && visionCone.IsDisplayObject())
					{
						float playerCameraToNorthAngle = playerCameraRotation - cellNorthRotation;
						float playerCameraToNorthAngleDeg = playerCameraToNorthAngle * 180 * std::numbers::inv_pi;

						RE::GFxValue::DisplayInfo visionConeDisplayInfo;
						visionCone.GetDisplayInfo(&visionConeDisplayInfo);
						visionConeDisplayInfo.SetRotation(playerCameraToNorthAngleDeg);
						visionCone.SetDisplayInfo(visionConeDisplayInfo);
					}
					else
					{
						static bool warnedMissingVisionCone = false;
						if (!warnedMissingVisionCone)
						{
							logger::warn("Advance: could not reach VisionCone; vision cone rotation will not be updated");
							warnedMissingVisionCone = true;
						}
					}
				}

			}

			isCameraUpdatePending = true;
		}
	}

	bool Minimap::UpdateCamera()
	{
		// Every pointer below belongs to the engine and can be absent for a frame around a load
		// (1.7.3, rule 14): a missing one skips this frame's camera update rather than crashing it.
		RE::PlayerCharacter* player = RE::PlayerCharacter::GetSingleton();
		RE::TES* tes = RE::TES::GetSingleton();
		RE::LoadedAreaBound* loadedAreaBound = tes ? tes->GetRuntimeData2().loadedAreaBound : nullptr;
		if (!player || !cameraContext || !cameraContext->defaultState || !loadedAreaBound)
		{
			static bool s_warned = false;
			if (!s_warned)
			{
				logger::warn("UpdateCamera: skipped - {} is not available yet (logged once)",
					!player ? "the player" : !cameraContext ? "the local-map camera" :
					!cameraContext->defaultState ? "the camera's default state" : "the loaded-area bound");
				s_warned = true;
			}
			return false;
		}

		RE::NiPoint3 playerPos = player->GetPosition();
		cameraContext->defaultState->initialPosition.x = playerPos.x;
		cameraContext->defaultState->initialPosition.y = playerPos.y;

		// Recenter on the player - EXCEPT while hold-to-pan is active. This runs every frame, so
		// it used to wipe the pan offsets ProcessThumbstick/ProcessMouseMove had just written:
		// panning was dead from the moment 1.5.8 reintroduced it. While the player is panning,
		// their offset IS the camera position; the zeroing returns the moment the button is
		// released, which also gives the vanilla-style recenter-on-release for free (author pad
		// report, 2026-09-01).
		if (!inputControlledMode)
		{
			cameraContext->defaultState->translation = RE::NiPoint3::Zero();
		}

		cameraContext->Update();

#if RUNTIME_LINE == 17
		// By offset, as line 1: +0x78 (7.2 boundsMin, line 1 maxExtent) first, +0x84 second. See SetLocalMapExtents.
		cameraContext->SetAreaBounds(loadedAreaBound->boundsMin, loadedAreaBound->boundsMax);
#else
		cameraContext->SetAreaBounds(loadedAreaBound->maxExtent, loadedAreaBound->minExtent);
#endif
		return true;
	}

	void Minimap::PreRender()
	{
		if (IsVisible() && IsShown())
		{
			// Set by Advance, so the world is drawn once per frame the HUD advanced - and only
			// after the camera it is drawn through has been updated for this frame.
			if (isCameraUpdatePending)
			{
				isCameraUpdatePending = false;

				// The two calls below are the only things the minimap does to the GAME'S OWN
				// scene graph, and neither is safe to do while a cell is streaming in: the fog
				// overlay attaches to live cells, and the off-screen render culls them. Skipping
				// them leaves the last drawn picture in the local-map render target, which is
				// what the player keeps seeing until the world has settled.
				//
				// The gates above stay first and are never bypassed. Reuse only decides, once they have said a redraw
				// is allowed, whether one is needed: a held frame and a reused frame both leave the target alone.
				perf::Tick();

				const auto now = std::chrono::steady_clock::now();
				const bool afterGap = now - lastPassAt > kPictureGap;
				lastPassAt = now;

				if (!ShouldRedrawWorld())
				{
					perf::Count(perf::Outcome::kHeld);
				}
				else
				{
					// Built before the draw, so an epoch bump arriving during it forces the next frame to redraw.
					PictureKey key;
					const bool haveKey = BuildPictureKey(key);

					const auto maxAge = std::chrono::milliseconds(settings::performance::maxPictureAgeMs);
					const bool tooOld = now - lastPictureAt >= maxAge;

					// Before the reuse test: capturing a tile leaves the target alone, so it goes on while the picture is reused.
					if (haveKey)
					{
						ServiceInteriorCache(key, now);
					}

					perf::Reason why = perf::Reason::kReuseOff;
					bool reuse = false;
					if (haveKey && settings::performance::reusePicture)
					{
						if (!hasPicture) { why = perf::Reason::kFirst; }
						else if (afterGap) { why = perf::Reason::kGap; }
						else if (tooOld) { why = perf::Reason::kAge; }
						else { reuse = PictureStillGood(key, why); }
					}

					if (reuse)
					{
						perf::Count(perf::Outcome::kReused);
					}
					else
					{
						perf::Count(why);

						if (isFogOfWarEnabled)
						{
							UpdateFogOfWarIfNeeded(now);
						}

						bool drew = false;
						if (haveKey && InteriorCacheUsable(key))
						{
							const perf::ScopedTimer composeTimer{ perf::Section::kCompose };
							perf::GpuBegin(perf::Section::kGpuCompose);
							drew = RenderOffScreen(PassMode::kCompose, &key);
							perf::GpuEnd();
							perf::Count(perf::Outcome::kComposed);
						}
						else
						{
							const perf::ScopedTimer renderTimer{ perf::Section::kRender };
							perf::GpuBegin();
							drew = RenderOffScreen();
							perf::GpuEnd();
							perf::Count(perf::Outcome::kRedrawn);
						}

						hasPicture = drew && haveKey;
						if (hasPicture)
						{
							lastPictureKey = key;
							lastPictureAt = now;
						}
					}
				}
			}
		}
	}

}
