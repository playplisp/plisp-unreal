// Linux has no delay-loading, so PLispRuntime links libplisp_capi.so and the system loader must find it before the
// module can load at all. Its rpath reaches only the module's own folder (and an absolute path from the machine that
// built it), and a precompiled plugin (BuildPlugin, Fab) does not get the copy that PLispLib.Build.cs asks for. This
// module loads first and opens the library from wherever the plugin carries it. The library's SONAME is
// libplisp_capi.so (tools/build-plisp-capi.sh), so PLispRuntime's dependency then resolves to the copy already open.
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

#if PLATFORM_LINUX
#include <dlfcn.h>
#endif

DEFINE_LOG_CATEGORY_STATIC(LogPlispLoader, Log, All);

class FPLispLoaderModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
#if PLATFORM_LINUX
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("PLisp"));
		if (!Plugin)
		{
			return;
		}
		const FString Base = FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir());
		for (const FString& Candidate : {FPaths::Combine(Base, TEXT("Binaries/Linux/libplisp_capi.so")),
				FPaths::Combine(Base, TEXT("Source/PLispLib/lib/Linux/libplisp_capi.so")),
				FPaths::Combine(Base, TEXT("Binaries/ThirdParty/PLispLib/Linux/libplisp_capi.so"))})
		{
			if (FPaths::FileExists(Candidate))
			{
				Handle = dlopen(TCHAR_TO_UTF8(*Candidate), RTLD_NOW | RTLD_GLOBAL);
				if (Handle)
				{
					UE_LOG(LogPlispLoader, Log, TEXT("p'lisp library preloaded from %s"), *Candidate);
					return;
				}
				UE_LOG(LogPlispLoader, Warning, TEXT("p'lisp library at %s did not open: %s"), *Candidate, UTF8_TO_TCHAR(dlerror()));
			}
		}
		UE_LOG(LogPlispLoader, Error, TEXT("p'lisp library not found under %s; PLispRuntime will not load."), *Base);
#endif
	}

	virtual void ShutdownModule() override
	{
		// The library stays open until the process exits, as in PLispRuntime.
	}

private:
	void* Handle = nullptr;
};

IMPLEMENT_MODULE(FPLispLoaderModule, PLispLoader)
