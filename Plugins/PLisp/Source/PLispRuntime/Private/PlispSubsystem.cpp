#include "PlispSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Camera/CameraActor.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/IPluginManager.h"
#include "Internationalization/Regex.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "PlispComponent.h"
#include "PlispSettings.h"
#include "PlispValues.h"

static TAutoConsoleVariable<int32> CVarPlispPerActor(
	TEXT("plisp.PerActor"), 0,
	TEXT("Tracer: 0 = one crossing per frame for every tick (plisp.unreal.rt/step); 1 = one crossing per actor."));

static FAutoConsoleCommandWithWorldAndArgs CmdPlispBench(
	TEXT("plisp.bench"), TEXT("plisp.bench N [script]: spawn N cubes running a script (default Plisp/bench.plisp; the demo is Plisp/orbiter.plisp)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (World && World->GetGameInstance())
		{
			if (UPlispSubsystem* Sub = World->GetGameInstance()->GetSubsystem<UPlispSubsystem>())
			{
				Sub->StartBench(Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 1000,
					Args.Num() > 1 ? Args[1] : FString(TEXT("Plisp/bench.plisp")));
			}
		}
	}));

static constexpr uint16 PlayPort = 7888;
static constexpr uint32 StepBudget = 5000000;

TStatId UPlispSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UPlispSubsystem, STATGROUP_Tickables);
}

int32 UPlispSubsystem::NreplPort() const
{
	uint16 Port = 0;
	if (Repl)
	{
		plisp_nrepl_port(Repl, &Port);
	}
	return Port;
}

FString UPlispSubsystem::ErrorText() const { return P ? FString(UTF8_TO_TCHAR(plisp_error(P))) : TEXT(""); }

void UPlispSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (!Plisp::IsLibraryLoaded())
	{
		return;
	}

	plisp_config Cfg{StepBudget, 0};
	if (plisp_open(&Cfg, &P) != PLISP_OK)
	{
		char Buf[512];
		size_t Len = 0;
		plisp_open_error(Buf, sizeof Buf, &Len);
		UE_LOG(LogPlisp, Error, TEXT("plisp_open failed: %s"), UTF8_TO_TCHAR(Buf));
		P = nullptr;
		return;
	}

	Plisp::RegisterHostFunctions(P, this);

	for (const TCHAR* File : {TEXT("plisp-exports.plisp"), TEXT("plisp-unreal.plisp")})
	{
		const FString Prelude = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("PLisp"))->GetBaseDir(),
			TEXT("Resources/Prelude"), File);
		FString Src;
		if (!FFileHelper::LoadFileToString(Src, *Prelude) || !Eval(Src))
		{
			UE_LOG(LogPlisp, Error, TEXT("p'lisp prelude failed to load from %s"), *Prelude);
		}
	}

	// Handles made here, before any frame, live as long as the instance.
	plisp_eval(P, "plisp.unreal.rt/step", 20, &StepFn);
	plisp_eval(P, "plisp.unreal.rt/run", 19, &RunFn);
	plisp_eval(P, "plisp.unreal.rt/add!", 20, &AddFn);
	plisp_eval(P, "plisp.unreal.rt/remove!", 23, &RemoveFn);
	plisp_eval(P, "plisp.unreal.rt/handles", 23, &HandlesFn);
	plisp_eval(P, "plisp.unreal.rt/set-exports!", 28, &SetExportsFn);
	plisp_eval(P, "plisp.unreal.rt/set-export!", 27, &SetExportFn);
	IdKey = Plisp::Kw(P, "ue/id");

#if !UE_BUILD_SHIPPING
	// nREPL: loopback only (CADR-0231). The first game instance gets 7888 and .nrepl-port; others any free port.
	if (plisp_nrepl_start(P, PlayPort, &Repl) != PLISP_OK)
	{
		Repl = nullptr;
		plisp_nrepl_start(P, 0, &Repl);
	}
	if (Repl)
	{
		uint16 Port = 0;
		plisp_nrepl_port(Repl, &Port);
		UE_LOG(LogPlisp, Log, TEXT("nREPL listening on 127.0.0.1:%d"), Port);
		if (Port == PlayPort)
		{
			bWroteNreplPort = true;
			FFileHelper::SaveStringToFile(FString::FromInt(Port), *FPaths::Combine(FPaths::ProjectDir(), TEXT(".nrepl-port")));
		}
	}
#endif

	FParse::Value(FCommandLine::Get(), TEXT("PlispBench="), PendingBench);
	FParse::Value(FCommandLine::Get(), TEXT("PlispScript="), PendingScript);
	FParse::Value(FCommandLine::Get(), TEXT("PlispQuitAfter="), QuitAfter);
	if (FParse::Param(FCommandLine::Get(), TEXT("PlispPerActor")))
	{
		CVarPlispPerActor->Set(1);
	}
}

void UPlispSubsystem::Deinitialize()
{
	Flush(); // end-play of actors removed while p'lisp was busy
	if (Repl) // the library may not have loaded (a quarantined download): its functions are then null
	{
		plisp_nrepl_stop(Repl);
	}
	Repl = nullptr;
	if (bWroteNreplPort) // so an editor never finds a port nobody listens on
	{
		IFileManager::Get().Delete(*FPaths::Combine(FPaths::ProjectDir(), TEXT(".nrepl-port")));
	}
	if (P)
	{
		plisp_free(P);
	}
	P = nullptr;
	Objects.Empty();
	Ids.Empty();
	Scripts.Empty();
	ComponentNs.Empty();
	Components.Empty();
	Pending.Empty();
	Waiting.Empty();
	Super::Deinitialize();
}

bool UPlispSubsystem::Eval(const FString& Source, FString* OutEdn, bool bFlush)
{
	if (!P)
	{
		return false;
	}
	const FTCHARToUTF8 Utf8(*Source);
	if (Busy())
	{
		// From a Blueprint or C++ function that a script called: plisp.h does not allow re-entry yet.
		Say(TEXT("p'lisp cannot be called from inside a p'lisp call yet (CallScript from a function a script called)"), true);
		return false;
	}
	plisp_status S;
	{
		FDepth In(Depth);
		const plisp_frame F = plisp_frame_push(P);
		plisp_val Out = PLISP_NIL;
		S = plisp_eval(P, Utf8.Get(), Utf8.Length(), &Out);
		if (S == PLISP_OK && OutEdn)
		{
			*OutEdn = Plisp::ToEdn(P, Out);
		}
		if (S != PLISP_OK)
		{
			Say(ErrorText(), true);
		}
		plisp_frame_pop(P, F);
	}
	if (bFlush)
	{
		Flush();
	}
	return S == PLISP_OK;
}

bool UPlispSubsystem::LoadScript(const FString& AbsPath, FString& OutNs)
{
	const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*AbsPath);
	const FScript* Known = Scripts.Find(AbsPath);
	if (Known && Known->Stamp >= Stamp)
	{
		OutNs = Known->Ns;
		return Known->bOk;
	}
	const bool bReload = Known && Known->bEverOk; // loaded before: tell the runtime, rebind events
	// Recorded before evaluating, so a failure waits for the file to change instead of retrying every check.
	Scripts.Add(AbsPath, {Known ? Known->Ns : FString(), Stamp, false, bReload});

	FString Src;
	if (!FFileHelper::LoadFileToString(Src, *AbsPath))
	{
		Say(FString::Printf(TEXT("cannot read %s"), *AbsPath), true);
		return false;
	}
	FRegexMatcher M(FRegexPattern(TEXT("\\(ns\\s+([^\\s\\)]+)")), Src);
	if (!M.FindNext())
	{
		Say(FString::Printf(TEXT("%s has no (ns ...) form"), *AbsPath), true);
		return false;
	}
	OutNs = M.GetCaptureGroup(1);
	if (!Eval(Src, nullptr, false))
	{
		FString Rel = AbsPath;
		FPaths::MakePathRelativeTo(Rel, *FPaths::ProjectDir());
		Say(FString::Printf(TEXT("%s did not load (error above); its actors wait until you save a fix"), *Rel), true);
		return false;
	}
	Scripts.Add(AbsPath, {OutNs, Stamp, true, true});
	{
		// Its exports (read from the text, as the editor reads them): defaults for new actors, and for live ones
		// on a reload. Lines the reader cannot take are warnings; the rest of the file still runs.
		FDepth In(Depth);
		const plisp_frame F = plisp_frame_push(P);
		const FTCHARToUTF8 U(*Src);
		plisp_val A[2] = {Plisp::Str(P, OutNs), PLISP_NIL};
		plisp_string(P, U.Get(), U.Length(), &A[1]);
		plisp_val Errs = PLISP_NIL;
		if (plisp_call(P, SetExportsFn, A, 2, &Errs) != PLISP_OK)
		{
			Say(ErrorText(), true);
		}
		else
		{
			size_t Ne = 0;
			plisp_count(P, Errs, &Ne);
			for (size_t I = 0; I < Ne; ++I)
			{
				plisp_val E = PLISP_NIL;
				plisp_nth(P, Errs, I, &E);
				Say(FString::Printf(TEXT("%s: %s"), *OutNs, *Plisp::ToText(P, E)), false);
			}
		}
		plisp_frame_pop(P, F);
	}
	if (bReload)
	{
		Eval(FString::Printf(TEXT("(plisp.unreal.rt/reloaded! \"%s\")"), *OutNs), nullptr, false);
		UE_LOG(LogPlisp, Log, TEXT("Reloaded %s"), *OutNs);
		// The new file may define event functions the old one did not, or drop some.
		for (const TPair<int64, FString>& C : ComponentNs)
		{
			if (C.Value == OutNs)
			{
				if (UPlispComponent* Comp = Components.FindRef(C.Key).Get())
				{
					BindEvents(Comp, OutNs);
				}
			}
		}
	}
	// Components that could not attach while this file was broken attach now (at the next flush).
	if (TArray<TWeakObjectPtr<UPlispComponent>>* W = Waiting.Find(AbsPath))
	{
		for (const TWeakObjectPtr<UPlispComponent>& C : *W)
		{
			if (C.IsValid())
			{
				Pending.Add({EOp::Attach, C});
			}
		}
		Waiting.Remove(AbsPath);
	}
	return true;
}

void UPlispSubsystem::CheckReloads()
{
	TArray<FString> Paths;
	Scripts.GetKeys(Paths);
	for (const FString& Path : Paths)
	{
		FString Ns;
		LoadScript(Path, Ns);
	}
}

void UPlispSubsystem::LogErrors(plisp_val Errors)
{
	size_t N = 0;
	if (plisp_count(P, Errors, &N) != PLISP_OK)
	{
		if (Errors != PLISP_NIL)
		{
			Say(Plisp::ToDisplay(P, Errors), true);
		}
		return;
	}
	for (size_t I = 0; I < N; ++I)
	{
		plisp_val E = PLISP_NIL;
		plisp_nth(P, Errors, I, &E);
		Say(Plisp::ToDisplay(P, E), true);
	}
}

void UPlispSubsystem::Say(const FString& Line, bool bError)
{
	if (bError)
	{
		++ErrorCount;
		UE_LOG(LogPlisp, Error, TEXT("%s"), *Line);
	}
	else
	{
		UE_LOG(LogPlisp, Log, TEXT("%s"), *Line);
	}
#if !UE_BUILD_SHIPPING
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, bError ? 10.f : 5.f, bError ? FColor::Red : FColor::Cyan,
			TEXT("p'lisp: ") + Line);
	}
#endif
}

void UPlispSubsystem::Attach(UPlispComponent* Component)
{
	if (!P)
	{
		return;
	}
	if (Busy())
	{
		Pending.Add({EOp::Attach, Component});
		return;
	}
	AttachNow(Component);
	Flush();
}

void UPlispSubsystem::Detach(UPlispComponent* Component, const TCHAR* Reason)
{
	if (!P)
	{
		return;
	}
	if (Component->PlispId == 0)
	{
		// Never attached, or its attach is still queued: drop that, so it neither begins nor ends.
		Pending.RemoveAll([Component](const FOp& Op) { return Op.Kind == EOp::Attach && Op.Component.Get() == Component; });
		for (TPair<FString, TArray<TWeakObjectPtr<UPlispComponent>>>& W : Waiting)
		{
			W.Value.Remove(Component);
		}
		return;
	}
	const int64 Id = Component->PlispId;
	Component->PlispId = 0; // no more events for it
	if (Busy())
	{
		FOp Op{EOp::Detach};
		Op.Id = Id;
		Op.Reason = Reason;
		Pending.Add(MoveTemp(Op));
		return;
	}
	DetachNow(Id, Reason);
	Flush();
}

void UPlispSubsystem::QueueEvent(UPlispComponent* Component, FEvent&& Event)
{
	if (!P || Component->PlispId == 0)
	{
		return;
	}
	if (Busy())
	{
		FOp Op{EOp::Event, Component};
		Op.Id = Component->PlispId;
		Op.Event = MoveTemp(Event);
		Pending.Add(MoveTemp(Op));
		return;
	}
	DispatchNow(Component->PlispId, Event);
	Flush();
}

void UPlispSubsystem::QueueSignal(UPlispComponent* Component, FName Signal, FPlispSignalArgs&& Args)
{
	FOp Op{EOp::Signal, Component};
	Op.Signal = Signal;
	for (UObject* O : Args.Objects)
	{
		Op.SignalObjects.Add(O);
	}
	Args.Objects.Reset();
	Op.SignalArgs = MoveTemp(Args);
	Pending.Add(MoveTemp(Op));
	if (!Busy())
	{
		Flush();
	}
}

plisp_val UPlispSubsystem::ExportValues(UPlispComponent* Component)
{
	TArray<plisp_val> Kv;
	const UPropertyBag* Bag = Component->Exports.GetPropertyBagStruct();
	const uint8* Mem = Component->Exports.GetValue().GetMemory();
	for (const FPlispExportInfo& Info : Component->ExportInfo)
	{
		const FPropertyBagPropertyDesc* D = Bag ? Bag->FindPropertyDescByName(Info.Prop) : nullptr;
		plisp_val V = PLISP_NIL;
		if (D && D->CachedProperty && Mem
			&& Plisp::ToPlispProp(this, const_cast<FProperty*>(D->CachedProperty), D->CachedProperty->ContainerPtrToValuePtr<void>(Mem), &V))
		{
			const FTCHARToUTF8 K(*Info.Key);
			plisp_val Key = PLISP_NIL;
			plisp_keyword(P, K.Get(), K.Length(), &Key);
			Kv.Add(Key);
			Kv.Add(V);
		}
	}
	plisp_val Out = PLISP_NIL;
	plisp_map(P, Kv.GetData(), Kv.Num() / 2, &Out);
	return Out;
}

void UPlispSubsystem::PushExports(UPlispComponent* Component)
{
	if (!P || !Component || !ComponentNs.Contains(Component->PlispId))
	{
		return;
	}
	if (Busy())
	{
		UE_LOG(LogPlisp, Warning, TEXT("%s: p'lisp was busy, so this Details-panel edit did not reach the running script"),
			*GetNameSafe(Component->GetOwner()));
		return;
	}
	FDepth In(Depth);
	const plisp_frame F = plisp_frame_push(P);
	const plisp_val Values = ExportValues(Component);
	size_t Count = 0;
	plisp_count(P, Values, &Count);
	for (size_t I = 0; I < Count; ++I)
	{
		plisp_val A[3] = {PLISP_NIL, PLISP_NIL, PLISP_NIL};
		plisp_int(P, Component->PlispId, &A[0]);
		plisp_entry(P, Values, I, &A[1], &A[2]);
		plisp_val Out = PLISP_NIL;
		if (plisp_call(P, SetExportFn, A, 3, &Out) != PLISP_OK)
		{
			Say(ErrorText(), true);
		}
	}
	plisp_frame_pop(P, F);
}

void UPlispSubsystem::Flush()
{
	// Each op may queue more (an end-play that destroys another actor). The cap stops a loop of scripts that keep
	// spawning and destroying each other from hanging the frame; the rest wait for the next frame.
	int32 Budget = 10000;
	while (!Busy() && Pending.Num() > 0 && Budget-- > 0)
	{
		const FOp Op = Pending[0];
		Pending.RemoveAt(0);
		switch (Op.Kind)
		{
		case EOp::Attach:
			if (UPlispComponent* C = Op.Component.Get())
			{
				AttachNow(C);
			}
			break;
		case EOp::Detach:
			DetachNow(Op.Id, Op.Reason);
			break;
		case EOp::Event:
			if (ComponentNs.Contains(Op.Id))
			{
				DispatchNow(Op.Id, Op.Event);
			}
			break;
		case EOp::Signal:
			if (UPlispComponent* C = Op.Component.Get())
			{
				FPlispSignalArgs Args = Op.SignalArgs;
				for (const TWeakObjectPtr<UObject>& O : Op.SignalObjects)
				{
					Args.Objects.Add(O.Get()); // None if it was destroyed meanwhile
				}
				C->OnPlispSignal.Broadcast(Op.Signal, Args);
			}
			break;
		}
	}
}

void UPlispSubsystem::AttachNow(UPlispComponent* Component)
{
	const FString Abs = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Component->Script.FilePath);
	if (Component->Script.FilePath.IsEmpty())
	{
		Say(FString::Printf(TEXT("%s has no script file set"), *Component->GetPathName()), true);
		return;
	}
	FString Ns;
	if (!LoadScript(Abs, Ns))
	{
		Waiting.FindOrAdd(Abs).AddUnique(Component); // attaches when a save fixes the file
		return;
	}
	Component->PlispId = IdOf(Component);
	ComponentNs.Add(Component->PlispId, Ns);
	Components.Add(Component->PlispId, Component);

	{
		FDepth In(Depth);
		const plisp_frame F = plisp_frame_push(P);
		plisp_val Args[5] = {PLISP_NIL, Plisp::Str(P, Ns), Plisp::ObjectRef(this, Component), PLISP_NIL, PLISP_NIL};
		plisp_int(P, Component->PlispId, &Args[0]);

		// The starting state from the Details panel, as EDN.
		const FString StateText = Component->State.TrimStartAndEnd();
		plisp_kind Kind = PLISP_K_NIL;
		if (!StateText.IsEmpty())
		{
			const FTCHARToUTF8 Utf8(*StateText);
			if (plisp_read_edn(P, Utf8.Get(), Utf8.Length(), &Args[3]) != PLISP_OK
				|| plisp_kind_of(P, Args[3], &Kind) != PLISP_OK || Kind != PLISP_K_MAP)
			{
				Say(FString::Printf(TEXT("%s: State should be an EDN map such as {:speed 2.0}, not %s"),
					*Component->GetOwner()->GetActorNameOrLabel(), *StateText), true);
				Args[3] = PLISP_NIL;
			}
		}
		if (Args[3] == PLISP_NIL)
		{
			plisp_map(P, nullptr, 0, &Args[3]);
		}

		Args[4] = ExportValues(Component);

		plisp_val Out = PLISP_NIL;
		if (plisp_call(P, AddFn, Args, 5, &Out) != PLISP_OK)
		{
			Say(ErrorText(), true);
		}
		else if (Out != PLISP_NIL)
		{
			LogErrors(Out);
		}
		plisp_frame_pop(P, F);
	}
	if (Component->PlispId != 0) // begin-play may have destroyed its own actor
	{
		BindEvents(Component, Ns);
	}
}

void UPlispSubsystem::BindEvents(UPlispComponent* Component, const FString& Ns)
{
	bool B[3] = {false, false, false};
	{
		FDepth In(Depth);
		const plisp_frame F = plisp_frame_push(P);
		plisp_val Arg = Plisp::Str(P, Ns);
		plisp_val Out = PLISP_NIL;
		if (plisp_call(P, HandlesFn, &Arg, 1, &Out) == PLISP_OK)
		{
			for (size_t I = 0; I < 3; ++I)
			{
				plisp_val V = PLISP_NIL;
				plisp_nth(P, Out, I, &V);
				plisp_to_bool(P, V, &B[I]);
			}
		}
		plisp_frame_pop(P, F);
	}
	Component->BindEvents(B[0], B[1], B[2]);
}

void UPlispSubsystem::DetachNow(int64 Id, const FString& Reason)
{
	{
		FDepth In(Depth);
		const plisp_frame F = plisp_frame_push(P);
		plisp_val Args[2] = {PLISP_NIL, Plisp::Kw(P, TCHAR_TO_UTF8(*Reason))};
		plisp_int(P, Id, &Args[0]);
		plisp_val Out = PLISP_NIL;
		if (plisp_call(P, RemoveFn, Args, 2, &Out) != PLISP_OK)
		{
			Say(ErrorText(), true);
		}
		else if (Out != PLISP_NIL)
		{
			LogErrors(Out);
		}
		plisp_frame_pop(P, F);
	}
	ComponentNs.Remove(Id);
	Components.Remove(Id);
}

void UPlispSubsystem::DispatchNow(int64 Id, const FEvent& Event)
{
	FDepth In(Depth);
	const plisp_frame F = plisp_frame_push(P);
	TArray<plisp_val, TInlineAllocator<2>> Items;
	Items.Add(Plisp::ObjectRef(this, Event.Other.Get()));
	if (Event.bHit)
	{
		const double Imp[3] = {Event.Impulse.X, Event.Impulse.Y, Event.Impulse.Z};
		const double Loc[3] = {Event.Location.X, Event.Location.Y, Event.Location.Z};
		const double Nor[3] = {Event.Normal.X, Event.Normal.Y, Event.Normal.Z};
		plisp_val Kvs[6] = {Plisp::Kw(P, "impulse"), Plisp::Doubles(P, Imp, 3), Plisp::Kw(P, "location"),
			Plisp::Doubles(P, Loc, 3), Plisp::Kw(P, "normal"), Plisp::Doubles(P, Nor, 3)};
		plisp_val Hit = PLISP_NIL;
		plisp_map(P, Kvs, 3, &Hit);
		Items.Add(Hit);
	}
	plisp_val Args[3] = {PLISP_NIL, Plisp::Str(P, Event.Fn), PLISP_NIL};
	plisp_int(P, Id, &Args[0]);
	plisp_vector(P, Items.GetData(), Items.Num(), &Args[2]);
	plisp_val Out = PLISP_NIL;
	if (plisp_call(P, RunFn, Args, 3, &Out) != PLISP_OK)
	{
		Say(ErrorText(), true);
	}
	else if (Out != PLISP_NIL)
	{
		Say(Plisp::ToDisplay(P, Out), true);
	}
	plisp_frame_pop(P, F);
}

void UPlispSubsystem::RunStep(float DeltaTime)
{
	const double T0 = FPlatformTime::Seconds();
	FDepth In(Depth);
	const plisp_frame F = plisp_frame_push(P);
	plisp_val Dt = PLISP_NIL;
	plisp_double(P, DeltaTime, &Dt);
	if (CVarPlispPerActor.GetValueOnGameThread() == 0)
	{
		plisp_val Errors = PLISP_NIL;
		if (plisp_call(P, StepFn, &Dt, 1, &Errors) != PLISP_OK)
		{
			Say(TEXT("step: ") + ErrorText(), true);
		}
		else
		{
			LogErrors(Errors);
		}
	}
	else
	{
		plisp_val Tick = Plisp::Str(P, TEXT("tick"));
		plisp_val DtVec = PLISP_NIL;
		plisp_vector(P, &Dt, 1, &DtVec);
		for (const TPair<int64, FString>& C : ComponentNs)
		{
			const plisp_frame G = plisp_frame_push(P);
			plisp_val Args[3] = {PLISP_NIL, Tick, DtVec};
			plisp_int(P, C.Key, &Args[0]);
			plisp_val Out = PLISP_NIL;
			if (plisp_call(P, RunFn, Args, 3, &Out) == PLISP_OK && Out != PLISP_NIL)
			{
				Say(Plisp::ToDisplay(P, Out), true);
			}
			plisp_frame_pop(P, G);
		}
	}
	plisp_frame_pop(P, F);

	StepSeconds += FPlatformTime::Seconds() - T0;
	++StepFrames;
	const double Now = FPlatformTime::Seconds();
	if (Now >= NextReport)
	{
		if (StepFrames > 0 && NextReport > 0)
		{
			UE_LOG(LogPlisp, Log, TEXT("step: %.3f ms per frame over %d frames, %d scripted actors, %s"),
				1000.0 * StepSeconds / StepFrames, StepFrames, ComponentNs.Num(),
				CVarPlispPerActor.GetValueOnGameThread() ? TEXT("one crossing per actor") : TEXT("one crossing per frame"));
		}
		StepSeconds = 0;
		StepFrames = 0;
		NextReport = Now + 2.0;
	}
}

void UPlispSubsystem::Tick(float DeltaTime)
{
	LastDeltaSeconds = DeltaTime;
	UWorld* World = GetWorld();
	const bool bPlaying = World && World->HasBegunPlay() && !World->IsPaused();

	if (bPlaying && !bSceneStarted)
	{
		bSceneStarted = true;
		StartScene();
	}

	if (PendingBench > 0 && bPlaying)
	{
		StartBench(PendingBench, PendingScript);
		PendingBench = 0;
	}

	const double Now = FPlatformTime::Seconds();
	if (bPlaying && QuitAfter > 0 && QuitAt == 0)
	{
		QuitAt = Now + QuitAfter; // engine start and map load do not count
	}
	if (Now >= NextReloadCheck)
	{
		CheckReloads();
		NextReloadCheck = Now + 0.25;
	}

	Flush();
	if (bPlaying && ComponentNs.Num() > 0)
	{
		RunStep(DeltaTime);
		Flush(); // events and spawns from this frame's ticks
	}

	if (Repl)
	{
		{
			FDepth In(Depth);
			plisp_nrepl_poll(Repl, 0);
		}
		Flush();
	}

	if (QuitAt > 0 && Now >= QuitAt)
	{
		QuitAfter = 0;
		QuitAt = 0;
		FPlatformMisc::RequestExit(false);
	}
}

void UPlispSubsystem::CallScript(UPlispComponent* Component, const FString& Function, const FString& ArgsEdn)
{
	if (!P || Component->PlispId == 0)
	{
		return;
	}
	if (Busy())
	{
		Say(TEXT("Call Script cannot run from inside a p'lisp call yet"), true);
		return;
	}
	{
		FDepth In(Depth);
		const plisp_frame F = plisp_frame_push(P);
		plisp_val Args[3] = {PLISP_NIL, Plisp::Str(P, Function), PLISP_NIL};
		plisp_int(P, Component->PlispId, &Args[0]);
		const FString Edn = ArgsEdn.TrimStartAndEnd().IsEmpty() ? FString(TEXT("[]")) : ArgsEdn;
		const FTCHARToUTF8 Utf8(*Edn);
		plisp_kind K = PLISP_K_NIL;
		if (plisp_read_edn(P, Utf8.Get(), Utf8.Length(), &Args[2]) != PLISP_OK
			|| plisp_kind_of(P, Args[2], &K) != PLISP_OK || K != PLISP_K_VECTOR)
		{
			Say(FString::Printf(TEXT("Call Script %s: args should be an EDN vector such as [1 \"two\" :three], not %s"),
				*Function, *ArgsEdn), true);
		}
		else
		{
			plisp_val Out = PLISP_NIL;
			if (plisp_call(P, RunFn, Args, 3, &Out) != PLISP_OK)
			{
				Say(ErrorText(), true);
			}
			else if (Out != PLISP_NIL)
			{
				Say(Plisp::ToDisplay(P, Out), true);
			}
		}
		plisp_frame_pop(P, F);
	}
	Flush();
}

void UPlispSubsystem::StartScene()
{
	FString Path = GetDefault<UPlispSettings>()->StartupScript.FilePath;
	FParse::Value(FCommandLine::Get(), TEXT("PlispScene="), Path);
	UWorld* World = GetWorld();
	if (Path.IsEmpty() || !World || PendingBench > 0) // plisp.bench runs on its own
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.Name = TEXT("PlispScene");
	Params.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
	AActor* Scene = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	if (!Scene)
	{
		return;
	}
	UPlispComponent* C = NewObject<UPlispComponent>(Scene);
	C->Script.FilePath = Path;
	Scene->AddInstanceComponent(C);
	C->RegisterComponent();
	UE_LOG(LogPlisp, Log, TEXT("scene: %s"), *Path);
}

void UPlispSubsystem::StartBench(int32 Count, const FString& ScriptPath)
{
	UWorld* World = GetWorld();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!World || !Cube)
	{
		return;
	}
	const int32 Side = FMath::CeilToInt(FMath::Sqrt(static_cast<float>(Count)));
	for (int32 I = 0; I < Count; ++I)
	{
		const FVector Pos(400.0 + 60.0 * (I % Side), 60.0 * (I / Side) - 30.0 * Side, 200.0);
		AStaticMeshActor* A = World->SpawnActor<AStaticMeshActor>(Pos, FRotator::ZeroRotator);
		if (!A)
		{
			continue;
		}
		A->SetMobility(EComponentMobility::Movable);
		A->GetStaticMeshComponent()->SetStaticMesh(Cube);
		A->SetActorScale3D(FVector(0.25));
		UPlispComponent* C = NewObject<UPlispComponent>(A);
		C->Script.FilePath = ScriptPath;
		A->AddInstanceComponent(C);
		C->RegisterComponent(); // the actor has begun play, so this runs the component's BeginPlay
	}
	UE_LOG(LogPlisp, Log, TEXT("bench: spawned %d cubes running %s"), Count, *ScriptPath);

	// A fixed camera on the grid, with mouse look and movement off, so a recording stays framed.
	// The grid's middle cube, and a camera behind and above it at a distance that fits the grid's width.
	const double Span = 60.0 * Side;
	const FVector Center(400.0 + 30.0 * (Side - 1), 60.0 * (Side / 2) - 30.0 * Side, 200.0);
	// Aiming a little short of the middle lifts the grid to the centre of the frame.
	const FVector CamPos = Center + FVector(-0.8 * Span, 0.0, 0.6 * Span);
	const FVector Aim = Center - FVector(0.15 * Span, 0.0, 0.0);
	if (ACameraActor* Cam = World->SpawnActor<ACameraActor>(CamPos, (Aim - CamPos).Rotation()))
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			PC->SetViewTarget(Cam);
			PC->SetIgnoreLookInput(true);
			PC->SetIgnoreMoveInput(true);
		}
	}
}
