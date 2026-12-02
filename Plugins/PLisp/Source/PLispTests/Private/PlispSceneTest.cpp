// Editor test: the sample scene (Project Settings > Plugins > p'lisp > Startup Script) builds the demo when Play
// starts, and Space drops a cube. Runs in a new blank level, with no window.

#include "CoreMinimal.h"
#include "Editor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "InputCoreTypes.h"
#include "Misc/AutomationTest.h"
#include "PlispSettings.h"
#include "PlispSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"

namespace
{
class FPlispSceneCheck : public IAutomationLatentCommand
{
public:
	explicit FPlispSceneCheck(FAutomationTestBase* InTest) : Test(InTest) {}

	virtual bool Update() override
	{
		const double Now = FPlatformTime::Seconds();
		switch (Step)
		{
		case 0:
			{
				FRequestPlaySessionParams Params;
				Params.WorldType = EPlaySessionWorldType::PlayInEditor;
				GEditor->RequestPlaySession(Params);
			}
			Step = 1;
			Since = Now;
			return false;
		case 1:
			if (GEditor->PlayWorld && GEditor->PlayWorld->HasBegunPlay())
			{
				Step = 2;
				Since = Now;
			}
			else if (Now - Since > 60)
			{
				Test->AddError(TEXT("Play did not start within 60 s"));
				return true;
			}
			return false;
		case 2:
			if (Now - Since < 1.0)
			{
				return false;
			}
			Press(IE_Pressed);
			Step = 3;
			return false;
		case 3:
			if (Now - Since < 4.5)
			{
				return false;
			}
			Press(IE_Released);
			Check();
			GEditor->RequestEndPlayMap();
			Step = 4;
			return false;
		default:
			return GEditor->PlayWorld == nullptr;
		}
	}

private:
	void Press(EInputEvent Event)
	{
		APlayerController* PC = GEditor->PlayWorld ? GEditor->PlayWorld->GetFirstPlayerController() : nullptr;
		if (!PC || !PC->PlayerInput)
		{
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
		if (!Test->TestTrue(TEXT("p'lisp instance in Play"), Sub && Sub->Instance()))
		{
			return;
		}
		FString Count, Drops, Gate;
		Sub->Eval(TEXT("(count @plisp.unreal.rt/objects)"), &Count);
		Sub->Eval(TEXT("(:drops (first (keep (fn [o] (when (= (:ns o) \"demo.scene\") (:state o))) (vals @plisp.unreal.rt/objects))))"), &Drops);
		Sub->Eval(TEXT("(:overlaps (first (filter #(= \"gate\" (:label %)) (map :state (vals @plisp.unreal.rt/objects)))))"), &Gate);
		Test->AddInfo(FString::Printf(TEXT("scene: %s scripted actors, %s drops, gate overlaps %s"), *Count, *Drops, *Gate));
		// The scene itself, 200 orbiters, the gate, the spinner, and one dropped cube.
		Test->TestEqual(TEXT("scripted actors"), Count, FString(TEXT("204")));
		Test->TestEqual(TEXT("Space dropped one cube"), Drops, FString(TEXT("1")));
		Test->TestTrue(TEXT("the gate counted the dropped cube (") + Gate + TEXT(")"), FCString::Atoi(*Gate) >= 1);
		Test->TestEqual(TEXT("no p'lisp errors"), Sub->ErrorCount, 0);
		Test->TestTrue(TEXT("a camera is the view target"),
			W->GetFirstPlayerController() && W->GetFirstPlayerController()->GetViewTarget()
			&& W->GetFirstPlayerController()->GetViewTarget()->GetClass()->GetName() == TEXT("CameraActor"));
	}

	FAutomationTestBase* Test;
	int32 Step = 0;
	double Since = 0;
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlispSceneTest, "PLisp.Sample.Scene",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPlispSceneTest::RunTest(const FString& Parameters)
{
	if (!TestTrue(TEXT("the sample's Startup Script is set"), !GetDefault<UPlispSettings>()->StartupScript.FilePath.IsEmpty()))
	{
		return false;
	}
	if (!TestNotNull(TEXT("a new level"), GEditor ? FAutomationEditorCommonUtils::CreateNewMap() : nullptr))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FPlispSceneCheck(this));
	return true;
}
