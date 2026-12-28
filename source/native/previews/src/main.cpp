// Bootstrap adapted from SkyHorizon3/SKSE-Example-Plugin (GPL-3.0).
#include "GameData.h"
#include "Hooks.h"
#include "InputHook.h"
#include "MenuDialogs.h"
#include "Plugin.h"
#include "PresetRuntime.h"
#include "PreviewTextures.h"
#include "Runtime.h"
#include "Scaleform.h"
#include "Settings.h"
#include "compat/NativeMessageBox.h"

#ifdef ORM_SKYRIM_VR
#	include <atomic>
namespace
{
	std::atomic_bool menuReady{ false };

	bool RegisterVR(RE::GFxMovieView* a_movie, RE::GFxValue* a_root)
	{
		return !menuReady.load() || openrm::scaleform::Register(a_movie, a_root);
	}
}
#endif

void MessageHandler(SKSE::MessagingInterface::Message* a_message)
{
	switch (a_message->type) {
	case SKSE::MessagingInterface::kPreLoadGame:
	case SKSE::MessagingInterface::kNewGame:
		openrm::dialogs::Cancel();
		openrm::compat::ClearMessageBoxes();
		openrm::presets::ResetRuntime(true);
		openrm::presets::PrepareForLoad();
		break;
	case SKSE::MessagingInterface::kDataLoaded:
		{
			const auto textures = openrm::PreviewTextures::GetSingleton();
			if (textures->Initialized()) {
				return;
			}
#ifdef ORM_SKYRIM_VR
			// Other plugins may have registered menu hooks after our load.
			if (!openrm::hooks::Install()) {
				return;
			}
#endif
			openrm::hooks::MenuWatch::Register();
			openrm::presets::InitializeRuntime(openrm::game::LoadAsset);
			textures->Initialize(openrm::game::GetHeadPartCatalog(), openrm::Settings::Load(openrm::game::GetIniPath()));
#ifndef ORM_SKYRIM_VR
			openrm::hooks::Install();
#endif
			textures->StartWorker();
#ifdef ORM_SKYRIM_VR
			menuReady.store(true);
#endif
		}
		break;
	default:
		break;
	}
}

SKSE_PLUGIN_VERSION = []() {
	SKSE::PluginVersionData v;
	v.PluginName(Plugin::NAME);
	v.PluginVersion(Plugin::VERSION);
	v.AuthorName("OpenRaceMenu contributors; template by SkyHorizon");
	openrm::AddressLibraryMetadata(v);
	return v;
}();

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* a_skse)
{
	if (!openrm::SupportedRuntime(a_skse)) {
		return false;
	}

	SKSE::Init(a_skse);

	SKSE::log::info("Game version : {}", a_skse->RuntimeVersion().string());

#ifdef ORM_SKYRIM_VR
	if (!SKSE::GetScaleformInterface() || !SKSE::GetMessagingInterface() || !SKSE::GetTaskInterface() ||
	    !openrm::hooks::Compatible()) {
		return false;
	}
#else
	openrm::input::Install();
#endif
	openrm::PreviewTextures::GetSingleton()->SetCacheDirectory(openrm::game::GetDirectory() / "Data/textures/interface/openrm/cache");

#ifdef ORM_SKYRIM_VR
	if (!SKSE::GetScaleformInterface()->Register(RegisterVR, "OpenRaceMenuPreviews")) {
		return false;
	}
	// SKSE retains the Scaleform callback. Keep the DLL loaded but inert if
	// the second registration fails, so that callback never points at freed code.
	if (!SKSE::GetMessagingInterface()->RegisterListener(MessageHandler)) {
		SKSE::log::error("VR menu disabled because SKSE messaging registration failed");
	}
	return true;
#else
	return SKSE::GetScaleformInterface()->Register(openrm::scaleform::Register, "OpenRaceMenuPreviews") &&
	       SKSE::GetMessagingInterface()->RegisterListener(MessageHandler);
#endif
}
