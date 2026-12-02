// Editor test: start and stop Play In Editor many times with scripted actors placed in the level, and check that
// scripts tick, events arrive, a script can destroy its own actor, nREPL comes back on the same port, and keys
// reach scripts. Run it with no window:
//   UnrealEditor PlispTracer.uproject -ExecCmds="Automation RunTests PLisp;Quit" -unattended -nullrhi -nosplash
// or from the editor: Tools > Session Frontend > Automation, filter "PLisp".

#include "CoreMinimal.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TriggerBox.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "HAL/PlatformMemory.h"
#include "InputCoreTypes.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "PlispComponent.h"
#include "PlispSettings.h"
#include "PlispSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, PLispTests);

namespace
{
constexpr int32 Cycles = 20;
constexpr double PlaySeconds = 2.5;

UPlispComponent* AddScript(AActor* A, const TCHAR* Script, const TCHAR* State = TEXT(""))
{
	UPlispComponent* C = NewObject<UPlispComponent>(A, NAME_None, RF_Transactional);
	C->Script.FilePath = Script;
	C->State = State;
	A->AddInstanceComponent(C);
	C->RegisterComponent();
	return C;
}

AStaticMeshActor* Cube(UWorld* W, const FVector& At, double Scale, bool bMovable)
{
	AStaticMeshActor* A = W->SpawnActor<AStaticMeshActor>(At, FRotator::ZeroRotator);
	A->SetMobility(bMovable ? EComponentMobility::Movable : EComponentMobility::Static);
	A->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	A->SetActorScale3D(FVector(Scale));
	return A;
}

/** Runs the cycles as a state machine, one step per editor frame. */
class FPlispPieCycles : public IAutomationLatentCommand
{
public:
	FPlispPieCycles(FAutomationTestBase* InTest, TArray<TWeakObjectPtr<AActor>> InPlaced)
		: Test(InTest), Placed(MoveTemp(InPlaced)) {}

	virtual bool Update() override
	{
		const double Now = FPlatformTime::Seconds();
		switch (Phase)
		{
		case EPhase::Start:
			if (GEditor->PlayWorld)
			{
				return false; // the last session has not ended yet
			}
			{
				FRequestPlaySessionParams Params;
				Params.WorldType = EPlaySessionWorldType::PlayInEditor;
				GEditor->RequestPlaySession(Params);
			}
			Phase = EPhase::WaitForWorld;
			Since = Now;
			return false;

		case EPhase::WaitForWorld:
			if (GEditor->PlayWorld && GEditor->PlayWorld->HasBegunPlay())
			{
				Phase = EPhase::Playing;
				Since = Now;
				bPressed = false;
			}
			else if (Now - Since > 60)
			{
				Test->AddError(FString::Printf(TEXT("cycle %d: Play did not start within 60 s"), Cycle + 1));
				return Finish();
			}
			return false;

		case EPhase::Playing:
			if (Cycle == 0 && !bPressed && Now - Since > 0.5)
			{
				PressSpace(IE_Pressed);
				bPressed = true;
			}
			if (Now - Since < PlaySeconds)
			{
				return false;
			}
			Check();
			if (Cycle == 0)
			{
				PressSpace(IE_Released);
			}
			GEditor->RequestEndPlayMap();
			Phase = EPhase::WaitForEnd;
			Since = Now;
			return false;

		case EPhase::WaitForEnd:
			if (GEditor->PlayWorld)
			{
				if (Now - Since > 60)
				{
					Test->AddError(TEXT("Play did not stop within 60 s"));
					return Finish();
				}
				return false;
			}
			if (Cycle == 1)
			{
				MemAfterFirst = FPlatformMemory::GetStats().UsedPhysical;
			}
			if (++Cycle >= Cycles)
			{
				const int64 Grew = static_cast<int64>(FPlatformMemory::GetStats().UsedPhysical) - static_cast<int64>(MemAfterFirst);
				Test->AddInfo(FString::Printf(TEXT("%d Play sessions; memory grew %.1f MB from session 2 to %d"),
					Cycles, Grew / (1024.0 * 1024.0), Cycles));
				return Finish();
			}
			Phase = EPhase::Start;
			return false;
		}
		return true;
	}

private:
	enum class EPhase { Start, WaitForWorld, Playing, WaitForEnd };

	void PressSpace(EInputEvent Event)
	{
		APlayerController* PC = GEditor->PlayWorld ? GEditor->PlayWorld->GetFirstPlayerController() : nullptr;
		if (!PC || !PC->PlayerInput)
		{
			Test->AddWarning(TEXT("no player input in this Play session; key test skipped"));
			return;
		}
#if ENGINE_MAJOR_VERSION > 5 || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 6)
		PC->PlayerInput->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar, Event, Event == IE_Pressed ? 1.f : 0.f));
#else
		PC->PlayerInput->InputKey(FInputKeyParams(EKeys::SpaceBar, Event, Event == IE_Pressed ? 1.0 : 0.0, false));
#endif
	}

	void Check()
	{
		UWorld* W = GEditor->PlayWorld;
		UPlispSubsystem* Sub = W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UPlispSubsystem>() : nullptr;
		const FString C = FString::Printf(TEXT("cycle %d: "), Cycle + 1);
		if (!Sub || !Sub->Instance())
		{
			Test->AddError(C + TEXT("no p'lisp instance in the Play world (is the library loaded?)"));
			return;
		}
		auto Ask = [&](const TCHAR* Src) {
			FString Out;
			if (!Sub->Eval(Src, &Out))
			{
				Test->AddError(C + TEXT("eval failed: ") + Src);
			}
			return Out;
		};
		const FString Count = Ask(TEXT("(count @plisp.unreal.rt/objects)"));
		const FString Ticks = Ask(TEXT("(reduce + 0 (keep (comp :ticks :state) (vals @plisp.unreal.rt/objects)))"));
		const FString Overlaps = Ask(TEXT("(reduce + 0 (keep (comp :overlaps :state) (vals @plisp.unreal.rt/objects)))"));
		const FString Hits = Ask(TEXT("(reduce + 0 (keep (comp :hits :state) (vals @plisp.unreal.rt/objects)))"));
		const FString Ended = Ask(TEXT("@test.destroyer/ended"));
		const FString Labels = Ask(TEXT("(sort (keep (comp :label :state) (vals @plisp.unreal.rt/objects)))"));
		const int32 Port = Sub->NreplPort();
		Test->TestEqual(C + TEXT("no p'lisp errors"), Sub->ErrorCount, 0);

		// mover, gate, faller live; the destroyer removed itself.
		Test->TestEqual(C + TEXT("scripted actors after the destroyer left"), Count, FString(TEXT("3")));
		Test->TestTrue(C + TEXT("the mover ticked (") + Ticks + TEXT(")"), FCString::Atoi(*Ticks) > 10);
		Test->TestTrue(C + TEXT("the gate saw an overlap (") + Overlaps + TEXT(")"), FCString::Atoi(*Overlaps) >= 1);
		Test->TestTrue(C + TEXT("the faller saw a hit (") + Hits + TEXT(")"), FCString::Atoi(*Hits) >= 1);
		Test->TestEqual(C + TEXT("the destroyer's end-play ran once"), Ended, FString(TEXT("[:destroyed]")));
		Test->TestEqual(C + TEXT("State from the Details panel arrived"), Labels, FString(TEXT("(\"faller\" \"gate\")")));
		if (Cycle == 0)
		{
			FirstPort = Port;
			Test->TestTrue(TEXT("nREPL listens in Play"), Port > 0);
			const FString Jumps = Ask(TEXT("(reduce + 0 (keep (comp :jumps :state) (vals @plisp.unreal.rt/objects)))"));
			const FString Down = Ask(TEXT("(plisp.unreal/key-down? :space-bar)"));
			Test->AddInfo(FString::Printf(TEXT("keys: key-down? %s, key-pressed? seen %s times"), *Down, *Jumps));
			Test->TestEqual(TEXT("a held key reads as down"), Down, FString(TEXT("true")));
		}
		else
		{
			Test->TestEqual(C + TEXT("nREPL gets the same port again"), Port, FirstPort);
		}
	}

	bool Finish()
	{
		GetMutableDefault<UPlispSettings>()->StartupScript.FilePath = SavedScene;
		for (const TWeakObjectPtr<AActor>& A : Placed)
		{
			if (AActor* Actor = A.Get())
			{
				Actor->Destroy();
			}
		}
		return true;
	}

	FAutomationTestBase* Test;
	TArray<TWeakObjectPtr<AActor>> Placed;
public:
	FString SavedScene;
private:
	EPhase Phase = EPhase::Start;
	int32 Cycle = 0;
	double Since = 0;
	bool bPressed = false;
	int32 FirstPort = 0;
	uint64 MemAfterFirst = 0;
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlispPieTest, "PLisp.PIE.StartStop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPlispPieTest::RunTest(const FString& Parameters)
{
	// A new blank level, so the test does not touch the project's maps (and World Partition stays out of it).
	UWorld* W = GEditor ? FAutomationEditorCommonUtils::CreateNewMap() : nullptr;
	if (!TestNotNull(TEXT("a new level"), W))
	{
		return false;
	}

	// Placed in the editor's level, set up as a user would in the Details panel; Play copies them.
	TArray<TWeakObjectPtr<AActor>> Placed;
	const FVector O(3000, 0, 0); // away from where the player spawns

	AStaticMeshActor* Mover = Cube(W, O + FVector(-400, 0, 100), 0.5, true);
	Mover->GetStaticMeshComponent()->SetGenerateOverlapEvents(true);
	AddScript(Mover, TEXT("Plisp/test/mover.plisp"));
	Placed.Add(Mover);

	ATriggerBox* Gate = W->SpawnActor<ATriggerBox>(O + FVector(0, 0, 100), FRotator::ZeroRotator);
	AddScript(Gate, TEXT("Plisp/events.plisp"), TEXT("{:label \"gate\"}"));
	Placed.Add(Gate);

	AStaticMeshActor* Floor = Cube(W, O + FVector(0, 600, 0), 4.0, false);
	Placed.Add(Floor);
	AStaticMeshActor* Faller = Cube(W, O + FVector(0, 600, 600), 0.5, true);
	Faller->GetStaticMeshComponent()->SetSimulatePhysics(true);
	AddScript(Faller, TEXT("Plisp/events.plisp"), TEXT("{:label \"faller\"}"));
	Placed.Add(Faller);

	AStaticMeshActor* Destroyer = Cube(W, O + FVector(0, -600, 100), 0.5, true);
	AddScript(Destroyer, TEXT("Plisp/test/destroyer.plisp"));
	Placed.Add(Destroyer);

	// The project's startup scene would add its own actors; this test places its own. Finish() puts it back.
	FPlispPieCycles* Cmd = new FPlispPieCycles(this, MoveTemp(Placed));
	Cmd->SavedScene = GetDefault<UPlispSettings>()->StartupScript.FilePath;
	GetMutableDefault<UPlispSettings>()->StartupScript.FilePath.Empty();
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShareable(Cmd));
	return true;
}
