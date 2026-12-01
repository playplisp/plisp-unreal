#include "PlispSubsystem.h"

#include "Engine/GameInstance.h"
#include "Camera/CameraActor.h"
#include "Engine/StaticMeshActor.h"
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

	const FString Prelude = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("PLisp"))->GetBaseDir(),
		TEXT("Resources/Prelude/plisp-unreal.plisp"));
	FString Src;
	if (!FFileHelper::LoadFileToString(Src, *Prelude) || !Eval(Src))
	{
		UE_LOG(LogPlisp, Error, TEXT("p'lisp prelude failed to load from %s"), *Prelude);
	}

	// Handles made here, before any frame, live as long as the instance.
	plisp_eval(P, "plisp.unreal.rt/step", 20, &StepFn);
	plisp_eval(P, "plisp.unreal.rt/run", 19, &RunFn);
	plisp_eval(P, "plisp.unreal.rt/add!", 20, &AddFn);
	plisp_eval(P, "plisp.unreal.rt/remove!", 23, &RemoveFn);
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
			FFileHelper::SaveStringToFile(FString::FromInt(Port), *FPaths::Combine(FPaths::ProjectDir(), TEXT(".nrepl-port")));
		}
	}
#endif

	FParse::Value(FCommandLine::Get(), TEXT("PlispBench="), PendingBench);
	FParse::Value(FCommandLine::Get(), TEXT("PlispScript="), PendingScript);
	double QuitAfter = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("PlispQuitAfter="), QuitAfter) && QuitAfter > 0)
	{
		QuitAt = FPlatformTime::Seconds() + QuitAfter;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("PlispPerActor")))
	{
		CVarPlispPerActor->Set(1);
	}
}

void UPlispSubsystem::Deinitialize()
{
	plisp_nrepl_stop(Repl);
	Repl = nullptr;
	plisp_free(P);
	P = nullptr;
	Objects.Empty();
	Ids.Empty();
	Scripts.Empty();
	ComponentNs.Empty();
	Super::Deinitialize();
}

bool UPlispSubsystem::Eval(const FString& Source, FString* OutEdn)
{
	if (!P)
	{
		return false;
	}
	const FTCHARToUTF8 Utf8(*Source);
	const plisp_frame F = plisp_frame_push(P);
	plisp_val Out = PLISP_NIL;
	const plisp_status S = plisp_eval(P, Utf8.Get(), Utf8.Length(), &Out);
	if (S == PLISP_OK && OutEdn)
	{
		*OutEdn = Plisp::ToEdn(P, Out);
	}
	if (S != PLISP_OK)
	{
		UE_LOG(LogPlisp, Error, TEXT("%s"), *ErrorText());
	}
	plisp_frame_pop(P, F);
	return S == PLISP_OK;
}

bool UPlispSubsystem::LoadScript(const FString& AbsPath, FString& OutNs)
{
	const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*AbsPath);
	if (const FScript* Known = Scripts.Find(AbsPath); Known && Known->Stamp >= Stamp)
	{
		OutNs = Known->Ns;
		return true;
	}
	FString Src;
	if (!FFileHelper::LoadFileToString(Src, *AbsPath))
	{
		UE_LOG(LogPlisp, Error, TEXT("Cannot read %s"), *AbsPath);
		return false;
	}
	FRegexMatcher M(FRegexPattern(TEXT("\\(ns\\s+([^\\s\\)]+)")), Src);
	if (!M.FindNext())
	{
		UE_LOG(LogPlisp, Error, TEXT("%s has no (ns ...) form"), *AbsPath);
		return false;
	}
	OutNs = M.GetCaptureGroup(1);
	if (!Eval(Src))
	{
		Scripts.Add(AbsPath, {OutNs, Stamp}); // do not retry until the file changes again
		return false;
	}
	const bool bReload = Scripts.Contains(AbsPath);
	Scripts.Add(AbsPath, {OutNs, Stamp});
	if (bReload)
	{
		Eval(FString::Printf(TEXT("(plisp.unreal.rt/reloaded! \"%s\")"), *OutNs));
		UE_LOG(LogPlisp, Log, TEXT("Reloaded %s"), *OutNs);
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

int64 UPlispSubsystem::IdOf(UObject* Object)
{
	if (!Object)
	{
		return 0;
	}
	if (const int64* Id = Ids.Find(Object))
	{
		return *Id;
	}
	const int64 Id = NextId++;
	Objects.Add(Id, Object);
	Ids.Add(Object, Id);
	return Id;
}

UObject* UPlispSubsystem::ObjectOf(int64 Id) const
{
	const TWeakObjectPtr<UObject>* W = Objects.Find(Id);
	return W ? W->Get() : nullptr;
}

void UPlispSubsystem::LogErrors(plisp_val Errors)
{
	size_t N = 0;
	if (plisp_count(P, Errors, &N) != PLISP_OK)
	{
		if (Errors != PLISP_NIL)
		{
			UE_LOG(LogPlisp, Error, TEXT("%s"), *Plisp::ToDisplay(P, Errors));
		}
		return;
	}
	for (size_t I = 0; I < N; ++I)
	{
		plisp_val E = PLISP_NIL;
		plisp_nth(P, Errors, I, &E);
		UE_LOG(LogPlisp, Error, TEXT("%s"), *Plisp::ToDisplay(P, E));
	}
}

void UPlispSubsystem::Attach(UPlispComponent* Component)
{
	if (!P)
	{
		return;
	}
	const FString Abs = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Component->Script.FilePath);
	FString Ns;
	if (!LoadScript(Abs, Ns))
	{
		return;
	}
	Component->PlispId = IdOf(Component);
	ComponentNs.Add(Component->PlispId, Ns);

	const plisp_frame F = plisp_frame_push(P);
	plisp_val Args[4] = {PLISP_NIL, Plisp::Str(P, Ns), Plisp::ObjectRef(this, Component), PLISP_NIL};
	plisp_int(P, Component->PlispId, &Args[0]);
	plisp_map(P, nullptr, 0, &Args[3]);
	plisp_val Out = PLISP_NIL;
	if (plisp_call(P, AddFn, Args, 4, &Out) != PLISP_OK)
	{
		UE_LOG(LogPlisp, Error, TEXT("%s"), *ErrorText());
	}
	else if (Out != PLISP_NIL)
	{
		LogErrors(Out);
	}
	plisp_frame_pop(P, F);
}

void UPlispSubsystem::Detach(UPlispComponent* Component, const TCHAR* Reason)
{
	if (!P || Component->PlispId == 0)
	{
		return;
	}
	const plisp_frame F = plisp_frame_push(P);
	plisp_val Args[2] = {PLISP_NIL, Plisp::Kw(P, TCHAR_TO_UTF8(Reason))};
	plisp_int(P, Component->PlispId, &Args[0]);
	plisp_val Out = PLISP_NIL;
	if (plisp_call(P, RemoveFn, Args, 2, &Out) == PLISP_OK && Out != PLISP_NIL)
	{
		LogErrors(Out);
	}
	plisp_frame_pop(P, F);
	ComponentNs.Remove(Component->PlispId);
}

void UPlispSubsystem::RunStep(float DeltaTime)
{
	const double T0 = FPlatformTime::Seconds();
	const plisp_frame F = plisp_frame_push(P);
	plisp_val Dt = PLISP_NIL;
	plisp_double(P, DeltaTime, &Dt);
	if (CVarPlispPerActor.GetValueOnGameThread() == 0)
	{
		plisp_val Errors = PLISP_NIL;
		if (plisp_call(P, StepFn, &Dt, 1, &Errors) != PLISP_OK)
		{
			UE_LOG(LogPlisp, Error, TEXT("step: %s"), *ErrorText());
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
				UE_LOG(LogPlisp, Error, TEXT("%s"), *Plisp::ToDisplay(P, Out));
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

	if (PendingBench > 0 && bPlaying)
	{
		StartBench(PendingBench, PendingScript);
		PendingBench = 0;
	}

	const double Now = FPlatformTime::Seconds();
	if (Now >= NextReloadCheck)
	{
		CheckReloads();
		NextReloadCheck = Now + 0.25;
	}

	if (bPlaying && ComponentNs.Num() > 0)
	{
		RunStep(DeltaTime);
	}

	if (Repl)
	{
		plisp_nrepl_poll(Repl, 0);
	}

	if (QuitAt > 0 && Now >= QuitAt)
	{
		QuitAt = 0;
		FPlatformMisc::RequestExit(false);
	}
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
