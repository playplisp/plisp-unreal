// Editor test: exports (typed Details-panel fields from a script's (def ^{:export ...})), live edits while
// playing, signals into Blueprint, and the editor's own REPL. Runs in a new blank level, with no window.

#include "CoreMinimal.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PlispComponent.h"
#include "PlispEditorSubsystem.h"
#include "PlispSettings.h"
#include "PlispSignalCatcher.h"
#include "PlispSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"

namespace
{
FString StateOf(UPlispSubsystem* Sub, UPlispComponent* C, const TCHAR* Key)
{
	FString Out;
	Sub->Eval(FString::Printf(TEXT("(get (plisp.unreal.rt/state-of %lld) %s)"), C->PlispId, Key), &Out);
	return Out;
}

class FPlispExportsPlay : public IAutomationLatentCommand
{
public:
	FPlispExportsPlay(FAutomationTestBase* InTest, AActor* InActor, FString InSavedScene)
		: Test(InTest), Actor(InActor), SavedScene(MoveTemp(InSavedScene)) {}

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
				Catcher = NewObject<UPlispSignalCatcher>();
				Catcher->AddToRoot();
			}
			else if (Now - Since > 60)
			{
				Test->AddError(TEXT("Play did not start within 60 s"));
				return Finish();
			}
			return false;
		case 2:
			if (Now - Since < 1.0)
			{
				return false;
			}
			CheckStart();
			Step = 3;
			Since = Now;
			return false;
		case 3:
			if (Now - Since < 0.5)
			{
				return false;
			}
			CheckLiveEdit();
			GEditor->RequestEndPlayMap();
			Step = 4;
			return false;
		default:
			return GEditor->PlayWorld == nullptr && Finish();
		}
	}

private:
	UPlispComponent* PlayComponent(UPlispSubsystem*& Sub)
	{
		UWorld* W = GEditor->PlayWorld;
		Sub = W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UPlispSubsystem>() : nullptr;
		AActor* A = W && Actor.IsValid() ? Cast<AActor>(StaticFindObject(AActor::StaticClass(), W->PersistentLevel, *Actor->GetName())) : nullptr;
		return A ? A->FindComponentByClass<UPlispComponent>() : nullptr;
	}

	void CheckStart()
	{
		UPlispSubsystem* Sub = nullptr;
		UPlispComponent* C = PlayComponent(Sub);
		if (!Test->TestNotNull(TEXT("the scripted actor in the Play world"), C) || !Sub)
		{
			return;
		}
		Test->TestEqual(TEXT("no p'lisp errors"), Sub->ErrorCount, 0);
		Test->TestEqual(TEXT("radius comes from the Details panel, as a double"), StateOf(Sub, C, TEXT(":radius")), FString(TEXT("25.0")));
		Test->TestEqual(TEXT("an enum export reaches the script as a keyword"), StateOf(Sub, C, TEXT(":team")), FString(TEXT(":blue")));
		Test->TestEqual(TEXT("an untouched export keeps the file's default"), StateOf(Sub, C, TEXT(":lives")), FString(TEXT("3")));
		Test->TestEqual(TEXT("a vector export"), StateOf(Sub, C, TEXT(":offset")), FString(TEXT("[0.0 0.0 100.0]")));
		Test->TestEqual(TEXT("State still wins over exports"), StateOf(Sub, C, TEXT(":label")), FString(TEXT("\"x\"")));

		// A signal from the REPL reaches Blueprint listeners (begin-play's has already fired).
		C->OnPlispSignal.AddDynamic(Catcher, &UPlispSignalCatcher::OnSignal);
		FString Out;
		Sub->Eval(FString::Printf(TEXT("(plisp.unreal/emit {:ue/id %lld} :fired 1.5 :red)"), C->PlispId), &Out);
		Test->TestEqual(TEXT("On p'lisp Signal fired once"), Catcher->Count, 1);
		Test->TestEqual(TEXT("its name and arguments"), Catcher->Last, FString(TEXT("fired 1.5 red")));

		// A live edit in the Details panel of the Play copy.
		C->Exports.SetValueDouble(TEXT("Radius"), 7.0);
		FProperty* Prop = UPlispComponent::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UPlispComponent, Exports));
		FPropertyChangedEvent E(Prop, EPropertyChangeType::ValueSet);
		C->PostEditChangeProperty(E);
	}

	void CheckLiveEdit()
	{
		UPlispSubsystem* Sub = nullptr;
		UPlispComponent* C = PlayComponent(Sub);
		if (!C || !Sub)
		{
			return;
		}
		Test->TestEqual(TEXT("a live edit reaches the running state"), StateOf(Sub, C, TEXT(":radius")), FString(TEXT("7.0")));
		Test->TestEqual(TEXT("and the next tick sees it"), StateOf(Sub, C, TEXT(":seen-radius")), FString(TEXT("7.0")));
		Test->TestEqual(TEXT("no p'lisp errors after the edit"), Sub->ErrorCount, 0);
	}

	bool Finish()
	{
		GetMutableDefault<UPlispSettings>()->StartupScript.FilePath = SavedScene;
		if (Catcher)
		{
			Catcher->RemoveFromRoot();
		}
		if (AActor* A = Actor.Get())
		{
			A->Destroy();
		}
		return true;
	}

	FAutomationTestBase* Test;
	TWeakObjectPtr<AActor> Actor;
	FString SavedScene;
	UPlispSignalCatcher* Catcher = nullptr;
	int32 Step = 0;
	double Since = 0;
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlispExportsTest, "PLisp.Exports",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPlispExportsTest::RunTest(const FString& Parameters)
{
	UWorld* W = GEditor ? FAutomationEditorCommonUtils::CreateNewMap() : nullptr;
	if (!TestNotNull(TEXT("a new level"), W))
	{
		return false;
	}

	// 1. A script's exports become typed fields when the Script is set, read without running the script.
	AStaticMeshActor* A = W->SpawnActor<AStaticMeshActor>(FVector(3000, 0, 100), FRotator::ZeroRotator);
	A->SetMobility(EComponentMobility::Movable);
	UPlispComponent* C = NewObject<UPlispComponent>(A, NAME_None, RF_Transactional);
	C->Script.FilePath = TEXT("Plisp/test/exporter.plisp");
	C->State = TEXT("{:label \"x\"}");
	A->AddInstanceComponent(C);
	C->RegisterComponent();
	TestEquals(TEXT("six exports"), C->ExportInfo.Num(), 6);
	const auto Radius = C->Exports.GetValueDouble(TEXT("Radius"));
	TestTrue(TEXT("Radius defaults to 10"), Radius.HasValue() && Radius.GetValue() == 10.0);
	const auto Team = C->Exports.GetValueName(TEXT("Team"));
	TestTrue(TEXT("Team defaults to red"), Team.HasValue() && Team.GetValue() == FName(TEXT("red")));
#if WITH_EDITORONLY_DATA
	const FPropertyBagPropertyDesc* Rd = C->Exports.FindPropertyDescByName(TEXT("Radius"));
	const FProperty* Rp = Rd ? Rd->CachedProperty : nullptr;
	TestTrue(TEXT("Radius has ClampMax 30"), Rp && Rp->GetMetaData(TEXT("ClampMax")) == TEXT("30.0"));
#endif

	// 2. Values set in the Details panel; an enum value that is not a choice goes back to the default.
	C->Exports.SetValueDouble(TEXT("Radius"), 25.0);
	C->Exports.SetValueName(TEXT("Team"), TEXT("green"));
	FProperty* Prop = UPlispComponent::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UPlispComponent, Exports));
	FPropertyChangedEvent E(Prop, EPropertyChangeType::ValueSet);
	C->PostEditChangeProperty(E);
	TestTrue(TEXT("green is not a team"), C->Exports.GetValueName(TEXT("Team")).GetValue() == FName(TEXT("red")));
	C->Exports.SetValueName(TEXT("Team"), TEXT("blue"));
	C->PostEditChangeProperty(E);

	// 3. A saved script with a new default keeps the values you set and moves the rest.
	{
		const FString Tmp = TEXT("Saved/PlispTest/reload.plisp");
		const FString Abs = FPaths::Combine(FPaths::ProjectDir(), Tmp);
		FFileHelper::SaveStringToFile(TEXT("(ns test.reload)\n(def ^{:export [:double {:min 0 :max 30}]} radius 10)\n(def ^:export lives 3)\n"), *Abs);
		UPlispComponent* R = NewObject<UPlispComponent>(A, NAME_None, RF_Transactional);
		R->Script.FilePath = Tmp;
		A->AddInstanceComponent(R);
		R->RegisterComponent();
		R->Exports.SetValueDouble(TEXT("Radius"), 20.0);
		FFileHelper::SaveStringToFile(TEXT("(ns test.reload)\n(def ^{:export [:double {:min 0 :max 30}]} radius 12)\n(def ^:export lives 5)\n(def ^:export speed 2.5)\n"), *Abs);
		R->RefreshExports(true);
		TestTrue(TEXT("your radius stays"), R->Exports.GetValueDouble(TEXT("Radius")).GetValue() == 20.0);
		TestTrue(TEXT("lives follows the new default"), R->Exports.GetValueInt32(TEXT("Lives")).GetValue() == 5);
		TestTrue(TEXT("a new export appears"), R->Exports.GetValueDouble(TEXT("Speed")).GetValue() == 2.5);
		A->RemoveInstanceComponent(R);
		R->DestroyComponent();
		IFileManager::Get().Delete(*Abs);
	}

	// 4. The editor's own REPL, with no Play running.
	UPlispEditorSubsystem* Ed = GEditor->GetEditorSubsystem<UPlispEditorSubsystem>();
	if (TestNotNull(TEXT("the editor's p'lisp instance"), Ed))
	{
		FString Out;
		TestTrue(TEXT("editor eval"), Ed->Eval(TEXT("(count (ue/find-all \"StaticMeshActor\"))"), Out));
		TestTrue(TEXT("it sees the level: ") + Out, FCString::Atoi(*Out) >= 1);
		TestTrue(TEXT("editor nREPL listens"), Ed->NreplPort() > 0);
		AddInfo(FString::Printf(TEXT("editor nREPL on %d"), Ed->NreplPort()));
	}

	// 5. Play: exports start the state, a signal reaches Blueprint, a live edit reaches the script.
	const FString Saved = GetDefault<UPlispSettings>()->StartupScript.FilePath;
	GetMutableDefault<UPlispSettings>()->StartupScript.FilePath.Empty();
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShareable(new FPlispExportsPlay(this, A, Saved)));
	return true;
}
