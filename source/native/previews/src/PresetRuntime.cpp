#include "PresetRuntime.h"
#include "GameData.h"
#include "PresetRuntimeState.h"

namespace openrm::presets
{
	Runtime* Runtime::GetSingleton()
	{
		static auto singleton = new Runtime();
		return singleton;
	}

	void Runtime::Initialize(ReadAsset a_reader)
	{
		read = std::move(a_reader);
		dataDirectory = game::GetDirectory() / "Data";
		previewActor->Initialize();
		session = "preset-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64());
		RunWorker();
	}

	std::uint64_t Runtime::CancelAll()
	{
		const auto sequence = ++serial;
		// A browser close, refresh or full menu close ends the cache epoch.
		// Moving between rows uses CancelRequest and leaves warm scenes alone.
		++cacheEpoch;
		std::optional<FrameResult> previous;
		{
			std::scoped_lock guard(resultMutex);
			completed.reset();
			rendering.reset();
			previous.swap(frame);
			requestedView.reset();
		}
		if (previous) {
			background.Retire([commands = std::move(previous->commands)] {});
		}
		engineWork.Cancel(sequence);
		background.Cancel(sequence);  // wakes an idle worker to release its resources
		return sequence;
	}

	void Runtime::ClearActor(std::uint64_t a_sequence)
	{
		if (serial != a_sequence) {
			return;
		}
		captureState.reset();
		prepared.reset();
		previewActor->ClearAppearance();
		actorTint.reset();
		// Collect the detached actor's tint on the worker without replacing
		// a newer preview request that might already have been queued.
		background.Wake();
	}

	void Runtime::Reset(bool a_refresh)
	{
		prefetchQueue.clear();
		userInFlight = 0;
		const auto sequence = CancelAll();
		live.reset();
		SKSE::GetTaskInterface()->AddTask([this, sequence] { ClearActor(sequence); });
		SKSE::log::debug("Preset browser {}: cancelling work and releasing preview caches ({})", a_refresh ? "refresh" : "close", sequence);
	}

	void Runtime::ReleaseScene()
	{
		const auto sequence = CancelAll();
		// no SKEE morphs or overlays left for the cosave
		SKSE::GetTaskInterface()->AddTask([this, sequence] { ClearActor(sequence); });
	}

	void Runtime::PrepareForLoad()
	{
		CancelAll();
		captureState.reset();
		prepared.reset();
		previewActor->ReleaseForLoad();
		actorTint.reset();
		background.Wake();
	}

	void InitializeRuntime(ReadAsset a_reader) { Runtime::GetSingleton()->Initialize(std::move(a_reader)); }
	void ResetRuntime(bool a_refresh) { Runtime::GetSingleton()->Reset(a_refresh); }
	void PrepareForLoad() { Runtime::GetSingleton()->PrepareForLoad(); }
	void ReleaseScene() { Runtime::GetSingleton()->ReleaseScene(); }
}
