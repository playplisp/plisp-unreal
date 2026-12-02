#include "PlispApi.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PlispComponent.h"
#include "PlispExports.h"
#include "Containers/Ticker.h"
#include "UObject/UObjectIterator.h"

DEFINE_LOG_CATEGORY(LogPlisp);

static void* GPlispLib = nullptr;

bool Plisp::IsLibraryLoaded() { return GPlispLib != nullptr; }

class FPLispRuntimeModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		const FString Base = IPluginManager::Get().FindPlugin(TEXT("PLisp"))->GetBaseDir();
#if PLATFORM_WINDOWS
		const FString Path = FPaths::Combine(Base, TEXT("Binaries/ThirdParty/PLispLib/Win64/plisp_capi.dll"));
#elif PLATFORM_MAC
		const FString Path = FPaths::Combine(Base, TEXT("Binaries/ThirdParty/PLispLib/Mac/libplisp_capi.dylib"));
#elif PLATFORM_LINUX
		const FString Path = FPaths::Combine(Base, TEXT("Binaries/ThirdParty/PLispLib/Linux/libplisp_capi.so"));
#else
		const FString Path;
#endif
		GPlispLib = Path.IsEmpty() ? nullptr : FPlatformProcess::GetDllHandle(*Path);
#if PLATFORM_WINDOWS
		if (!GPlispLib)
		{
			// A packaged game stages the DLL next to its executable (PLispLib.Build.cs RuntimeDependencies).
			const FString Staged = FPaths::Combine(FPlatformProcess::GetModulesDirectory(), TEXT("plisp_capi.dll"));
			GPlispLib = FPlatformProcess::GetDllHandle(*Staged);
		}
#endif
		if (GPlispLib)
		{
			UE_LOG(LogPlisp, Log, TEXT("p'lisp library loaded from %s"), *Path);
#if WITH_EDITOR
			if (GIsEditor)
			{
				// A saved script updates the export fields of its components in the level within a second.
				ExportsTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
				{
					for (TObjectIterator<UPlispComponent> It; It; ++It)
					{
						It->RefreshExports(false);
					}
					return true;
				}), 1.0f);
			}
#endif
		}
		else
		{
			UE_LOG(LogPlisp, Error, TEXT("p'lisp library could not load from %s. If the file is missing, run tools/build-plisp-capi.sh."), *Path);
#if PLATFORM_MAC
			// A zip downloaded with a browser is quarantined, and macOS will not load an unnotarized library from it.
			UE_LOG(LogPlisp, Error, TEXT("If this project came from a downloaded zip, clear the quarantine once in Terminal: xattr -dr com.apple.quarantine \"%s\""),
				*FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
#endif
		}
	}

	virtual void ShutdownModule() override
	{
#if WITH_EDITOR
		FTSTicker::GetCoreTicker().RemoveTicker(ExportsTicker);
		Plisp::ShutdownExportReader();
#endif
		// The library stays loaded until the process exits: instances are freed by their subsystems first,
		// and Unreal does not unload native libraries reliably mid-session.
	}

private:
	FTSTicker::FDelegateHandle ExportsTicker;
};

IMPLEMENT_MODULE(FPLispRuntimeModule, PLispRuntime)
