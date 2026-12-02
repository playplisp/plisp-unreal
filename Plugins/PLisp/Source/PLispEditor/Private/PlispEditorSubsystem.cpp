#include "PlispEditorSubsystem.h"

#include "Editor.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PlispValues.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, PLispEditor);

static constexpr uint16 EditorPort = 7889;

void UPlispEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Commandlets (cooking, packaging) and automation with -PlispNoEditorRepl get no instance.
	if (!Plisp::IsLibraryLoaded() || IsRunningCommandlet() || FParse::Param(FCommandLine::Get(), TEXT("PlispNoEditorRepl")))
	{
		return;
	}
	plisp_config Cfg{5000000, 0};
	if (plisp_open(&Cfg, &P) != PLISP_OK)
	{
		P = nullptr;
		return;
	}
	Plisp::RegisterHostFunctions(P, this);
	for (const TCHAR* File : {TEXT("plisp-exports.plisp"), TEXT("plisp-unreal.plisp")})
	{
		const FString Path = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("PLisp"))->GetBaseDir(),
			TEXT("Resources/Prelude"), File);
		FString Src, Out;
		if (!FFileHelper::LoadFileToString(Src, *Path) || !Eval(Src, Out))
		{
			UE_LOG(LogPlisp, Error, TEXT("editor REPL: the prelude did not load from %s: %s"), *Path, *Out);
		}
	}
	FString Ignored;
	Eval(TEXT("(ns user (:require [plisp.unreal :as ue]))"), Ignored);
	if (plisp_nrepl_start(P, EditorPort, &Repl) != PLISP_OK)
	{
		Repl = nullptr;
		plisp_nrepl_start(P, 0, &Repl); // another editor has 7889
	}
	if (Repl)
	{
		UE_LOG(LogPlisp, Log, TEXT("Editor nREPL listening on 127.0.0.1:%d (Play has its own, on 7888)"), NreplPort());
	}
}

void UPlispEditorSubsystem::Deinitialize()
{
	if (Repl)
	{
		plisp_nrepl_stop(Repl);
		Repl = nullptr;
	}
	if (P)
	{
		plisp_free(P);
		P = nullptr;
	}
	Objects.Empty();
	Ids.Empty();
	Super::Deinitialize();
}

void UPlispEditorSubsystem::Tick(float DeltaTime)
{
	LastDeltaSeconds = DeltaTime;
	if (Repl && !bInEval)
	{
		plisp_nrepl_poll(Repl, 0);
	}
}

TStatId UPlispEditorSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UPlispEditorSubsystem, STATGROUP_Tickables);
}

UWorld* UPlispEditorSubsystem::HostWorld() const
{
	return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
}

void UPlispEditorSubsystem::Say(const FString& Line, bool bError)
{
	if (bError)
	{
		UE_LOG(LogPlisp, Error, TEXT("%s"), *Line);
	}
	else
	{
		UE_LOG(LogPlisp, Log, TEXT("%s"), *Line);
	}
}

bool UPlispEditorSubsystem::Eval(const FString& Source, FString& OutEdn)
{
	if (!P || bInEval)
	{
		OutEdn = TEXT("the editor's p'lisp instance is not running");
		return false;
	}
	TGuardValue<bool> Guard(bInEval, true);
	const plisp_frame F = plisp_frame_push(P);
	const FTCHARToUTF8 U(*Source);
	plisp_val Out = PLISP_NIL;
	const bool bOk = plisp_eval(P, U.Get(), U.Length(), &Out) == PLISP_OK;
	OutEdn = bOk ? Plisp::ToEdn(P, Out) : FString(UTF8_TO_TCHAR(plisp_error(P)));
	plisp_frame_pop(P, F);
	return bOk;
}

int32 UPlispEditorSubsystem::NreplPort() const
{
	uint16 Port = 0;
	if (Repl)
	{
		plisp_nrepl_port(Repl, &Port);
	}
	return Port;
}
