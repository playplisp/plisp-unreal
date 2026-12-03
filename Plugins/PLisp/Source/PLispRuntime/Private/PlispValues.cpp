// Values across the boundary (unreal-scripting.md §8) and the host functions of plisp.unreal (§9).
#include "PlispValues.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Components/PrimitiveComponent.h"
#include "PlispComponent.h"
#include "PlispSubsystem.h"
#include "UObject/UObjectIterator.h"

namespace Plisp
{
FString ToEdn(plisp* P, plisp_val V)
{
	TArray<ANSICHAR> Buf;
	Buf.SetNumUninitialized(256);
	size_t Len = 0;
	if (plisp_print_edn(P, V, Buf.GetData(), Buf.Num(), &Len) != PLISP_OK)
	{
		return TEXT("#<unprintable>");
	}
	if (Len + 1 > static_cast<size_t>(Buf.Num()))
	{
		Buf.SetNumUninitialized(Len + 1);
		plisp_print_edn(P, V, Buf.GetData(), Buf.Num(), &Len);
	}
	return FString(UTF8_TO_TCHAR(Buf.GetData()));
}

FString ToText(plisp* P, plisp_val V)
{
	size_t Len = 0;
	plisp_to_string(P, V, nullptr, 0, &Len);
	TArray<ANSICHAR> Buf;
	Buf.SetNumZeroed(Len + 1);
	plisp_to_string(P, V, Buf.GetData(), Buf.Num(), &Len);
	return FString(UTF8_TO_TCHAR(Buf.GetData()));
}

FString ToName(plisp* P, plisp_val V)
{
	size_t Len = 0;
	if (plisp_to_name(P, V, nullptr, 0, &Len) != PLISP_OK)
	{
		plisp_kind K = PLISP_K_NIL;
		plisp_kind_of(P, V, &K);
		return K == PLISP_K_STRING ? ToText(P, V) : FString();
	}
	TArray<ANSICHAR> Buf;
	Buf.SetNumZeroed(Len + 1);
	plisp_to_name(P, V, Buf.GetData(), Buf.Num(), &Len);
	return FString(UTF8_TO_TCHAR(Buf.GetData()));
}

/**
 * A number as a double. What a script types stays exact (CADR-0237: 2.5 is an exact decimal, 1/2 a ratio), and
 * plisp_to_double refuses those (CADR-0243), so a literal like [0.0 0.0 999.0] would fail. Fall back to the
 * value's EDN text for them. Found by the tracer's C test.
 */
bool ReadDouble(plisp* P, plisp_val V, double* X)
{
	if (plisp_to_double(P, V, X) == PLISP_OK)
	{
		return true;
	}
	plisp_kind K = PLISP_K_NIL;
	if (plisp_kind_of(P, V, &K) != PLISP_OK || K != PLISP_K_OTHER)
	{
		return false;
	}
	FString Edn = ToEdn(P, V);
	Edn.RemoveFromEnd(TEXT("M"));
	FString Num, Den;
	if (Edn.Split(TEXT("/"), &Num, &Den))
	{
		if (!Num.IsNumeric() || !Den.IsNumeric()) return false;
		*X = FCString::Atod(*Num) / FCString::Atod(*Den);
		return true;
	}
	if (!Edn.IsNumeric()) return false;
	*X = FCString::Atod(*Edn);
	return true;
}

/** A vector of numbers into Xs, exact ones included (see ReadDouble). */
static bool ReadDoubles(plisp* P, plisp_val V, double* Xs, size_t Cap, size_t* N)
{
	if (plisp_to_doubles(P, V, Xs, Cap, N) == PLISP_OK)
	{
		return true;
	}
	size_t Count = 0;
	if (plisp_count(P, V, &Count) != PLISP_OK || Count > Cap)
	{
		return false;
	}
	for (size_t I = 0; I < Count; ++I)
	{
		plisp_val Item = PLISP_NIL;
		if (plisp_nth(P, V, I, &Item) != PLISP_OK || !ReadDouble(P, Item, &Xs[I]))
		{
			return false;
		}
	}
	*N = Count;
	return true;
}

FString ToDisplay(plisp* P, plisp_val V)
{
	plisp_kind K = PLISP_K_NIL;
	plisp_kind_of(P, V, &K);
	return K == PLISP_K_STRING ? ToText(P, V) : ToEdn(P, V);
}

plisp_val Str(plisp* P, const FString& S)
{
	const FTCHARToUTF8 U(*S);
	plisp_val V = PLISP_NIL;
	plisp_string(P, U.Get(), U.Length(), &V);
	return V;
}

plisp_val Kw(plisp* P, const char* Name)
{
	plisp_val V = PLISP_NIL;
	plisp_keyword(P, Name, FCStringAnsi::Strlen(Name), &V);
	return V;
}

plisp_val Doubles(plisp* P, const double* Xs, size_t N)
{
	plisp_val V = PLISP_NIL;
	plisp_doubles(P, Xs, N, &V);
	return V;
}

plisp_val ObjectRef(FPlispHost* Sub, UObject* Object)
{
	if (!Object)
	{
		return PLISP_NIL;
	}
	plisp* P = Sub->Instance();
	plisp_val Kv[2] = {Kw(P, "ue/id"), PLISP_NIL};
	plisp_int(P, Sub->IdOf(Object), &Kv[1]);
	plisp_val V = PLISP_NIL;
	plisp_map(P, Kv, 1, &V);
	return V;
}

UObject* ToObject(FPlispHost* Sub, plisp_val V)
{
	plisp* P = Sub->Instance();
	plisp_kind K = PLISP_K_NIL;
	if (plisp_kind_of(P, V, &K) != PLISP_OK || K != PLISP_K_MAP)
	{
		return nullptr;
	}
	plisp_val Id = PLISP_NIL;
	int64_t N = 0; // the C API type: int64 is long long on Linux, int64_t is long
	if (plisp_get(P, V, Kw(P, "ue/id"), &Id) != PLISP_OK || plisp_to_int(P, Id, &N) != PLISP_OK)
	{
		return nullptr;
	}
	return Sub->ObjectOf(N);
}

AActor* ToActor(FPlispHost* Sub, plisp_val V)
{
	UObject* O = ToObject(Sub, V);
	if (AActor* A = Cast<AActor>(O))
	{
		return A;
	}
	if (UActorComponent* C = Cast<UActorComponent>(O))
	{
		return C->GetOwner();
	}
	return nullptr;
}

// ---- Names -------------------------------------------------------------------------------------------

/** "set-actor-scale3d", "K2_SetActorScale3D" and "SetActorScale3D" all become "setactorscale3d". */
static FString Norm(FString S)
{
	S.RemoveFromStart(TEXT("K2_"));
	S.ReplaceInline(TEXT("-"), TEXT(""));
	S.ReplaceInline(TEXT("_"), TEXT(""));
	S.ReplaceInline(TEXT("!"), TEXT(""));
	S.ReplaceInline(TEXT("?"), TEXT(""));
	return S.ToLower();
}

static FString Kebab(const FString& S)
{
	FString Out;
	for (int32 I = 0; I < S.Len(); ++I)
	{
		const TCHAR C = S[I];
		const bool bUpper = FChar::IsUpper(C);
		if (I > 0 && bUpper)
		{
			const TCHAR Prev = S[I - 1];
			const bool bNextLower = I + 1 < S.Len() && FChar::IsLower(S[I + 1]);
			if (FChar::IsLower(Prev) || (FChar::IsUpper(Prev) && bNextLower))
			{
				Out.AppendChar(TEXT('-'));
			}
		}
		Out.AppendChar(C == TEXT('_') ? TEXT('-') : FChar::ToLower(C));
	}
	return Out;
}

static UFunction* FindFunctionNamed(UClass* Class, const FString& Name)
{
	static TMap<TPair<TWeakObjectPtr<UClass>, FString>, TWeakObjectPtr<UFunction>> Cache;
	const FString Want = Norm(Name);
	const TPair<TWeakObjectPtr<UClass>, FString> Key(Class, Want);
	if (const TWeakObjectPtr<UFunction>* Hit = Cache.Find(Key); Hit && Hit->IsValid())
	{
		return Hit->Get();
	}
	for (TFieldIterator<UFunction> It(Class, EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		if (Norm(It->GetName()) == Want)
		{
			Cache.Add(Key, *It);
			return *It;
		}
	}
	return nullptr;
}

static FProperty* FindPropertyNamed(UStruct* Struct, const FString& Name)
{
	const FString Want = Norm(Name);
	for (TFieldIterator<FProperty> It(Struct, EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		if (Norm(It->GetName()) == Want || Norm(It->GetAuthoredName()) == Want)
		{
			return *It;
		}
	}
	return nullptr;
}

UClass* FindClassNamed(const FString& Name)
{
	if (UClass* C = FindFirstObject<UClass>(*Name, EFindFirstObjectOptions::NativeFirst, ELogVerbosity::NoLogging))
	{
		return C;
	}
	return LoadObject<UClass>(nullptr, *Name); // a Blueprint class path, "/Game/BP_Rock.BP_Rock_C"
}

// ---- Values through reflection ------------------------------------------------------------------------


static bool StructToPlisp(FPlispHost* Sub, UScriptStruct* S, const void* Ptr, plisp_val* Out)
{
	plisp* P = Sub->Instance();
	if (S == TBaseStructure<FVector>::Get())
	{
		const FVector& V = *static_cast<const FVector*>(Ptr);
		const double Xs[3] = {V.X, V.Y, V.Z};
		return plisp_doubles(P, Xs, 3, Out) == PLISP_OK;
	}
	if (S == TBaseStructure<FVector2D>::Get())
	{
		const FVector2D& V = *static_cast<const FVector2D*>(Ptr);
		const double Xs[2] = {V.X, V.Y};
		return plisp_doubles(P, Xs, 2, Out) == PLISP_OK;
	}
	if (S == TBaseStructure<FLinearColor>::Get())
	{
		const FLinearColor& C = *static_cast<const FLinearColor*>(Ptr);
		const double Xs[4] = {C.R, C.G, C.B, C.A};
		return plisp_doubles(P, Xs, 4, Out) == PLISP_OK;
	}
	// Any other struct (FRotator, FTransform, FHitResult): a map of its fields, kebab-case.
	TArray<plisp_val> Kv;
	for (TFieldIterator<FProperty> It(S); It; ++It)
	{
		plisp_val K = Kw(P, TCHAR_TO_UTF8(*Kebab(It->GetAuthoredName())));
		plisp_val V = PLISP_NIL;
		if (!ToPlispProp(Sub, *It, It->ContainerPtrToValuePtr<void>(Ptr), &V))
		{
			V = PLISP_NIL;
		}
		Kv.Add(K);
		Kv.Add(V);
	}
	return plisp_map(P, Kv.GetData(), Kv.Num() / 2, Out) == PLISP_OK;
}

bool ToPlispProp(FPlispHost* Sub, FProperty* Prop, const void* Ptr, plisp_val* Out)
{
	plisp* P = Sub->Instance();
	if (FBoolProperty* B = CastField<FBoolProperty>(Prop))
	{
		return plisp_bool(P, B->GetPropertyValue(Ptr), Out) == PLISP_OK;
	}
	if (FEnumProperty* E = CastField<FEnumProperty>(Prop))
	{
		return plisp_int(P, E->GetUnderlyingProperty()->GetSignedIntPropertyValue(Ptr), Out) == PLISP_OK;
	}
	if (FNumericProperty* N = CastField<FNumericProperty>(Prop))
	{
		return N->IsFloatingPoint() ? plisp_double(P, N->GetFloatingPointPropertyValue(Ptr), Out) == PLISP_OK
			: plisp_int(P, N->GetSignedIntPropertyValue(Ptr), Out) == PLISP_OK;
	}
	if (FStrProperty* S = CastField<FStrProperty>(Prop))
	{
		*Out = Str(P, S->GetPropertyValue(Ptr));
		return true;
	}
	if (FNameProperty* Nm = CastField<FNameProperty>(Prop))
	{
		*Out = Str(P, Nm->GetPropertyValue(Ptr).ToString());
		return true;
	}
	if (FTextProperty* T = CastField<FTextProperty>(Prop))
	{
		*Out = Str(P, T->GetPropertyValue(Ptr).ToString());
		return true;
	}
	if (FSoftObjectProperty* So = CastField<FSoftObjectProperty>(Prop))
	{
		// An asset picked in the Details panel (an export's [:engine/asset ...]): load it, then pass its id.
		*Out = ObjectRef(Sub, So->GetPropertyValue(Ptr).LoadSynchronous());
		return true;
	}
	if (FObjectPropertyBase* O = CastField<FObjectPropertyBase>(Prop))
	{
		*Out = ObjectRef(Sub, O->GetObjectPropertyValue(Ptr));
		return true;
	}
	if (FStructProperty* St = CastField<FStructProperty>(Prop))
	{
		return StructToPlisp(Sub, St->Struct, Ptr, Out);
	}
	if (FArrayProperty* A = CastField<FArrayProperty>(Prop))
	{
		FScriptArrayHelper H(A, Ptr);
		TArray<plisp_val> Items;
		for (int32 I = 0; I < H.Num(); ++I)
		{
			plisp_val V = PLISP_NIL;
			ToPlispProp(Sub, A->Inner, H.GetRawPtr(I), &V);
			Items.Add(V);
		}
		return plisp_vector(P, Items.GetData(), Items.Num(), Out) == PLISP_OK;
	}
	return false;
}

static bool FromPlispProp(FPlispHost* Sub, FProperty* Prop, void* Ptr, plisp_val V, FString& Err)
{
	plisp* P = Sub->Instance();
	if (FBoolProperty* B = CastField<FBoolProperty>(Prop))
	{
		bool X = false;
		if (plisp_to_bool(P, V, &X) != PLISP_OK) { Err = TEXT("a boolean"); return false; }
		B->SetPropertyValue(Ptr, X);
		return true;
	}
	if (FEnumProperty* E = CastField<FEnumProperty>(Prop))
	{
		int64_t X = 0;
		if (plisp_to_int(P, V, &X) != PLISP_OK) { Err = TEXT("an integer (enum value)"); return false; }
		E->GetUnderlyingProperty()->SetIntPropertyValue(Ptr, static_cast<int64>(X));
		return true;
	}
	if (FNumericProperty* N = CastField<FNumericProperty>(Prop))
	{
		if (N->IsFloatingPoint())
		{
			double X = 0;
			if (!ReadDouble(P, V, &X)) { Err = TEXT("a number"); return false; }
			N->SetFloatingPointPropertyValue(Ptr, X);
		}
		else
		{
			int64_t X = 0;
			if (plisp_to_int(P, V, &X) != PLISP_OK) { Err = TEXT("an integer"); return false; }
			N->SetIntPropertyValue(Ptr, static_cast<int64>(X));
		}
		return true;
	}
	if (CastField<FStrProperty>(Prop) || CastField<FNameProperty>(Prop) || CastField<FTextProperty>(Prop))
	{
		plisp_kind K = PLISP_K_NIL;
		plisp_kind_of(P, V, &K);
		if (K != PLISP_K_STRING && K != PLISP_K_KEYWORD && K != PLISP_K_SYMBOL) { Err = TEXT("a string"); return false; }
		const FString S = ToName(P, V);
		if (FStrProperty* Sp = CastField<FStrProperty>(Prop)) Sp->SetPropertyValue(Ptr, S);
		else if (FNameProperty* Np = CastField<FNameProperty>(Prop)) Np->SetPropertyValue(Ptr, FName(*S));
		else CastField<FTextProperty>(Prop)->SetPropertyValue(Ptr, FText::FromString(S));
		return true;
	}
	if (FObjectPropertyBase* O = CastField<FObjectPropertyBase>(Prop))
	{
		UObject* Obj = ToObject(Sub, V);
		plisp_kind K = PLISP_K_NIL;
		plisp_kind_of(P, V, &K);
		if (K != PLISP_K_NIL && K != PLISP_K_MAP) { Err = FString::Printf(TEXT("a %s or nil"), *O->PropertyClass->GetName()); return false; }
		if (Obj && !Obj->IsA(O->PropertyClass)) { Err = FString::Printf(TEXT("a %s"), *O->PropertyClass->GetName()); return false; }
		O->SetObjectPropertyValue(Ptr, Obj);
		return true;
	}
	if (FStructProperty* St = CastField<FStructProperty>(Prop))
	{
		double Xs[4] = {0, 0, 0, 1};
		size_t N = 0;
		const bool bNums = ReadDoubles(P, V, Xs, 4, &N);
		if (St->Struct == TBaseStructure<FVector>::Get() && bNums && N == 3)
		{
			*static_cast<FVector*>(Ptr) = FVector(Xs[0], Xs[1], Xs[2]);
			return true;
		}
		if (St->Struct == TBaseStructure<FVector2D>::Get() && bNums && N == 2)
		{
			*static_cast<FVector2D*>(Ptr) = FVector2D(Xs[0], Xs[1]);
			return true;
		}
		if (St->Struct == TBaseStructure<FLinearColor>::Get() && bNums && (N == 3 || N == 4))
		{
			*static_cast<FLinearColor*>(Ptr) = FLinearColor(Xs[0], Xs[1], Xs[2], N == 4 ? Xs[3] : 1.0);
			return true;
		}
		// Any other struct from a map of its fields; missing fields keep their value.
		plisp_kind K = PLISP_K_NIL;
		plisp_kind_of(P, V, &K);
		if (K != PLISP_K_MAP) { Err = FString::Printf(TEXT("a map for %s"), *St->Struct->GetName()); return false; }
		for (TFieldIterator<FProperty> It(St->Struct); It; ++It)
		{
			plisp_val Field = PLISP_NIL;
			plisp_get(P, V, Kw(P, TCHAR_TO_UTF8(*Kebab(It->GetAuthoredName()))), &Field);
			if (Field != PLISP_NIL && !FromPlispProp(Sub, *It, It->ContainerPtrToValuePtr<void>(Ptr), Field, Err))
			{
				return false;
			}
		}
		return true;
	}
	Err = FString::Printf(TEXT("a type p'lisp cannot pass yet (%s)"), *Prop->GetCPPType());
	return false;
}

// ---- Host functions ------------------------------------------------------------------------------------

static plisp_status Fail(plisp* P, const FString& Msg)
{
	const FTCHARToUTF8 U(*Msg);
	plisp_set_error(P, U.Get(), U.Length());
	return PLISP_ERROR;
}

#define PLISP_HOST(Name) static plisp_status Name(plisp* P, const plisp_val* Args, size_t N, plisp_val* Out, void* Ud)
#define SUB static_cast<FPlispHost*>(Ud)

PLISP_HOST(Location)
{
	AActor* A = N >= 1 ? ToActor(SUB, Args[0]) : nullptr;
	if (!A) return PLISP_OK; // nil for a destroyed actor
	const FVector V = A->GetActorLocation();
	const double Xs[3] = {V.X, V.Y, V.Z};
	return plisp_doubles(P, Xs, 3, Out);
}

PLISP_HOST(SetLocation)
{
	AActor* A = N >= 2 ? ToActor(SUB, Args[0]) : nullptr;
	double Xs[3];
	size_t Got = 0;
	if (!A) return PLISP_OK;
	if (!ReadDoubles(P, Args[1], Xs, 3, &Got) || Got != 3) return Fail(P, TEXT("set-location!: expected [x y z]"));
	A->SetActorLocation(FVector(Xs[0], Xs[1], Xs[2]));
	return PLISP_OK;
}

PLISP_HOST(AddOffset)
{
	AActor* A = N >= 2 ? ToActor(SUB, Args[0]) : nullptr;
	double Xs[3];
	size_t Got = 0;
	if (!A) return PLISP_OK;
	if (!ReadDoubles(P, Args[1], Xs, 3, &Got) || Got != 3) return Fail(P, TEXT("add-offset!: expected [x y z]"));
	A->AddActorWorldOffset(FVector(Xs[0], Xs[1], Xs[2]));
	return PLISP_OK;
}

PLISP_HOST(Rotation)
{
	AActor* A = N >= 1 ? ToActor(SUB, Args[0]) : nullptr;
	if (!A) return PLISP_OK;
	const FRotator R = A->GetActorRotation();
	return StructToPlisp(SUB, TBaseStructure<FRotator>::Get(), &R, Out) ? PLISP_OK : PLISP_ERROR;
}

PLISP_HOST(Dt) { return plisp_double(P, SUB->LastDeltaSeconds, Out); }

PLISP_HOST(Time)
{
	const UWorld* W = SUB->HostWorld();
	return plisp_double(P, W ? W->GetTimeSeconds() : 0.0, Out);
}

PLISP_HOST(Sin)
{
	double X = 0;
	if (N < 1 || !ReadDouble(P, Args[0], &X)) return Fail(P, TEXT("sin: expected a number"));
	return plisp_double(P, FMath::Sin(X), Out);
}

PLISP_HOST(Cos)
{
	double X = 0;
	if (N < 1 || !ReadDouble(P, Args[0], &X)) return Fail(P, TEXT("cos: expected a number"));
	return plisp_double(P, FMath::Cos(X), Out);
}

PLISP_HOST(Log)
{
	FString Line;
	for (size_t I = 0; I < N; ++I)
	{
		Line += (I ? TEXT(" ") : TEXT("")) + ToDisplay(P, Args[I]);
	}
	UE_LOG(LogPlisp, Log, TEXT("%s"), *Line);
	return PLISP_OK;
}

PLISP_HOST(SpawnMesh)
{
	UWorld* W = SUB->HostWorld();
	double Xs[3] = {0, 0, 0};
	size_t Got = 0;
	if (N < 2 || !W || !ReadDoubles(P, Args[1], Xs, 3, &Got) || Got != 3)
		return Fail(P, TEXT("spawn-mesh: expected a mesh path and [x y z]"));
	const FString Path = ToName(P, Args[0]);
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path);
	if (!Mesh) return Fail(P, FString::Printf(TEXT("spawn-mesh: no static mesh at %s"), *Path));
	AStaticMeshActor* A = W->SpawnActor<AStaticMeshActor>(FVector(Xs[0], Xs[1], Xs[2]), FRotator::ZeroRotator);
	if (!A) return PLISP_OK;
	A->SetMobility(EComponentMobility::Movable);
	A->GetStaticMeshComponent()->SetStaticMesh(Mesh);
	if (N >= 3)
	{
		plisp_val Phys = PLISP_NIL;
		bool bPhys = false;
		plisp_get(P, Args[2], Kw(P, "physics"), &Phys);
		plisp_to_bool(P, Phys, &bPhys);
		A->GetStaticMeshComponent()->SetSimulatePhysics(bPhys);
	}
	*Out = ObjectRef(SUB, A);
	return PLISP_OK;
}

PLISP_HOST(Destroy)
{
	// self (a component) destroys its actor, as in (ue/destroy self).
	if (AActor* A = N >= 1 ? ToActor(SUB, Args[0]) : nullptr) A->Destroy();
	return PLISP_OK;
}

PLISP_HOST(FindAll)
{
	UWorld* W = SUB->HostWorld();
	UClass* C = N >= 1 ? FindClassNamed(ToName(P, Args[0])) : nullptr;
	if (!W || !C || !C->IsChildOf(AActor::StaticClass())) return Fail(P, TEXT("find-all: expected an actor class name"));
	TArray<plisp_val> Items;
	for (TActorIterator<AActor> It(W, C); It; ++It) Items.Add(ObjectRef(SUB, *It));
	return plisp_vector(P, Items.GetData(), Items.Num(), Out);
}

PLISP_HOST(Component)
{
	AActor* A = N >= 2 ? ToActor(SUB, Args[0]) : nullptr;
	UClass* C = N >= 2 ? FindClassNamed(ToName(P, Args[1])) : nullptr;
	if (!A || !C) return PLISP_OK;
	*Out = ObjectRef(SUB, A->FindComponentByClass(C));
	return PLISP_OK;
}

// ---- Input, polled from tick (§9). Keys are Unreal key names, any case, with or without dashes:
// "SpaceBar", :space-bar, "W", "LeftMouseButton", "Gamepad_FaceButton_Bottom". An optional last argument picks
// the local player (0 by default).

static APlayerController* PlayerFor(FPlispHost* Sub, plisp* P, const plisp_val* Args, size_t N, size_t At)
{
	int64_t Index = 0;
	if (N > At)
	{
		plisp_to_int(P, Args[At], &Index);
	}
	const UWorld* W = Sub->HostWorld();
	return W ? UGameplayStatics::GetPlayerController(W, static_cast<int32>(Index)) : nullptr;
}

/** A key by name, ignoring case, dashes and underscores: :space-bar, "SpaceBar", :gamepad-left-x, "Gamepad_LeftX". */
static bool KeyOf(plisp* P, plisp_val V, FKey& Out)
{
	static TMap<FString, FKey> ByName;
	if (ByName.Num() == 0)
	{
		TArray<FKey> All;
		EKeys::GetAllKeys(All);
		for (const FKey& K : All)
		{
			ByName.Add(Norm(K.GetFName().ToString()), K);
		}
	}
	const FKey* Found = ByName.Find(Norm(ToName(P, V)));
	Out = Found ? *Found : FKey();
	return Out.IsValid();
}

#define PLISP_KEY_HOST(Name, Expr) \
	PLISP_HOST(Name) \
	{ \
		FKey Key; \
		if (N < 1 || !KeyOf(P, Args[0], Key)) return Fail(P, TEXT("key-down?, key-pressed?, key-released?: expected a key name such as \"SpaceBar\" or :w")); \
		APlayerController* PC = PlayerFor(SUB, P, Args, N, 1); \
		return plisp_bool(P, PC && (Expr), Out); \
	}

PLISP_KEY_HOST(KeyDown, PC->IsInputKeyDown(Key))
PLISP_KEY_HOST(KeyPressed, PC->WasInputKeyJustPressed(Key))
PLISP_KEY_HOST(KeyReleased, PC->WasInputKeyJustReleased(Key))
#undef PLISP_KEY_HOST

PLISP_HOST(KeyValue)
{
	FKey Key;
	if (N < 1 || !KeyOf(P, Args[0], Key)) return Fail(P, TEXT("key-value: expected a key name such as \"Gamepad_LeftX\""));
	APlayerController* PC = PlayerFor(SUB, P, Args, N, 1);
	return plisp_double(P, PC ? PC->GetInputAnalogKeyState(Key) : 0.0, Out);
}

PLISP_HOST(MouseDelta)
{
	APlayerController* PC = PlayerFor(SUB, P, Args, N, 0);
	float X = 0, Y = 0;
	if (PC) PC->GetInputMouseDelta(X, Y);
	const double Xs[2] = {X, Y};
	return plisp_doubles(P, Xs, 2, Out);
}

PLISP_HOST(Print)
{
	FString Line;
	for (size_t I = 0; I < N; ++I)
	{
		Line += (I ? TEXT(" ") : TEXT("")) + ToDisplay(P, Args[I]);
	}
	SUB->Say(Line, false);
	return PLISP_OK;
}

// ---- Spawning (§9) -------------------------------------------------------------------------------------

static plisp_val Opt(plisp* P, plisp_val Map, const char* Key)
{
	plisp_val V = PLISP_NIL;
	plisp_kind K = PLISP_K_NIL;
	if (Map != PLISP_NIL && plisp_kind_of(P, Map, &K) == PLISP_OK && K == PLISP_K_MAP)
	{
		plisp_get(P, Map, Kw(P, Key), &V);
	}
	return V;
}

/**
 * (ue/spawn class [x y z] opts): any actor class by name ("StaticMeshActor", "CameraActor", "PointLight", a
 * Blueprint path). opts: :rotation [pitch yaw roll], :scale n or [x y z], :mesh "/Engine/BasicShapes/Cube",
 * :physics true, :overlaps true (trigger overlap events), :script "Plisp/x.plisp", :state {...}. With :script the new actor runs that script; its
 * begin-play runs as soon as the current call into p'lisp returns.
 */
PLISP_HOST(Spawn)
{
	UWorld* W = SUB->HostWorld();
	UClass* C = N >= 1 ? FindClassNamed(ToName(P, Args[0])) : nullptr;
	if (!W || !C || !C->IsChildOf(AActor::StaticClass()))
		return Fail(P, TEXT("spawn: expected an actor class name such as \"StaticMeshActor\""));
	double Xs[3] = {0, 0, 0};
	size_t Got = 0;
	if (N >= 2 && Args[1] != PLISP_NIL && (!ReadDoubles(P, Args[1], Xs, 3, &Got) || Got != 3))
		return Fail(P, TEXT("spawn: expected [x y z]"));
	const plisp_val Opts = N >= 3 ? Args[2] : PLISP_NIL;

	FRotator Rot = FRotator::ZeroRotator;
	if (plisp_val R = Opt(P, Opts, "rotation"); R != PLISP_NIL)
	{
		double Rs[3];
		if (!ReadDoubles(P, R, Rs, 3, &Got) || Got != 3) return Fail(P, TEXT("spawn: :rotation should be [pitch yaw roll]"));
		Rot = FRotator(Rs[0], Rs[1], Rs[2]);
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* A = W->SpawnActor<AActor>(C, FVector(Xs[0], Xs[1], Xs[2]), Rot, Params);
	if (!A) return PLISP_OK;

	if (plisp_val M = Opt(P, Opts, "mesh"); M != PLISP_NIL)
	{
		AStaticMeshActor* S = Cast<AStaticMeshActor>(A);
		const FString Path = ToName(P, M);
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path);
		if (!S || !Mesh)
		{
			A->Destroy();
			return Fail(P, FString::Printf(TEXT("spawn: :mesh needs a StaticMeshActor and a mesh path (%s)"), *Path));
		}
		S->SetMobility(EComponentMobility::Movable);
		S->GetStaticMeshComponent()->SetStaticMesh(Mesh);
	}
	if (plisp_val Sc = Opt(P, Opts, "scale"); Sc != PLISP_NIL)
	{
		double K = 1, Ks[3];
		if (ReadDouble(P, Sc, &K)) A->SetActorScale3D(FVector(K));
		else if (ReadDoubles(P, Sc, Ks, 3, &Got) && Got == 3) A->SetActorScale3D(FVector(Ks[0], Ks[1], Ks[2]));
		else return Fail(P, TEXT("spawn: :scale should be a number or [x y z]"));
	}
	if (plisp_val Ov = Opt(P, Opts, "overlaps"); Ov != PLISP_NIL)
	{
		bool bOverlaps = false;
		plisp_to_bool(P, Ov, &bOverlaps);
		if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(A->GetRootComponent()))
		{
			Root->SetGenerateOverlapEvents(bOverlaps); // off by default on static mesh actors
		}
	}
	if (plisp_val Ph = Opt(P, Opts, "physics"); Ph != PLISP_NIL)
	{
		bool bPhys = false;
		plisp_to_bool(P, Ph, &bPhys);
		if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(A->GetRootComponent()))
		{
			Root->SetMobility(EComponentMobility::Movable);
			Root->SetSimulatePhysics(bPhys);
		}
	}
	if (plisp_val Sp = Opt(P, Opts, "script"); Sp != PLISP_NIL)
	{
		UPlispComponent* Comp = NewObject<UPlispComponent>(A);
		Comp->Script.FilePath = ToName(P, Sp);
		if (plisp_val St = Opt(P, Opts, "state"); St != PLISP_NIL)
		{
			Comp->State = ToEdn(P, St);
		}
		A->AddInstanceComponent(Comp);
		Comp->RegisterComponent(); // BeginPlay -> attach, queued until this call returns
	}
	*Out = ObjectRef(SUB, A);
	return PLISP_OK;
}

PLISP_HOST(Player)
{
	*Out = ObjectRef(SUB, PlayerFor(SUB, P, Args, N, 0));
	return PLISP_OK;
}

static plisp_status Invoke(FPlispHost* Sub, UObject* Target, UFunction* Func, const plisp_val* Args, size_t N, plisp_val* Out)
{
	plisp* P = Sub->Instance();
	uint8* Buf = static_cast<uint8*>(FMemory_Alloca(FMath::Max(1, (int32)Func->ParmsSize)));
	FMemory::Memzero(Buf, Func->ParmsSize);
	FProperty* Ret = nullptr;
	size_t Next = 0;
	FString Err;
	bool bOk = true;
	for (TFieldIterator<FProperty> It(Func); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		It->InitializeValue_InContainer(Buf);
		if (It->HasAnyPropertyFlags(CPF_ReturnParm)) { Ret = *It; continue; }
		if (It->GetFName() == TEXT("WorldContextObject"))
		{
			CastField<FObjectPropertyBase>(*It)->SetObjectPropertyValue(It->ContainerPtrToValuePtr<void>(Buf), Sub->HostWorld());
			continue;
		}
		if (It->HasAnyPropertyFlags(CPF_OutParm) && !It->HasAnyPropertyFlags(CPF_ReferenceParm)) continue; // out-only
		if (bOk && Next < N && !FromPlispProp(Sub, *It, It->ContainerPtrToValuePtr<void>(Buf), Args[Next], Err))
		{
			Err = FString::Printf(TEXT("%s: argument %s should be %s"), *Func->GetName(), *It->GetName(), *Err);
			bOk = false;
		}
		++Next;
	}
	if (bOk && Next < N)
	{
		Err = FString::Printf(TEXT("%s takes %d arguments, got %d"), *Func->GetName(), static_cast<int32>(Next), static_cast<int32>(N));
		bOk = false;
	}
	if (bOk)
	{
		Target->ProcessEvent(Func, Buf);
		if (Ret) ToPlispProp(Sub, Ret, Ret->ContainerPtrToValuePtr<void>(Buf), Out);
	}
	for (TFieldIterator<FProperty> It(Func); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		It->DestroyValue_InContainer(Buf);
	}
	return bOk ? PLISP_OK : Fail(P, Err);
}

PLISP_HOST(Call)
{
	UObject* O = N >= 2 ? ToObject(SUB, Args[0]) : nullptr;
	if (!O) return PLISP_OK; // a call on a destroyed object does nothing
	const FString Name = ToName(P, Args[1]);
	UFunction* F = FindFunctionNamed(O->GetClass(), Name);
	if (!F && O->IsA<UPlispComponent>() && Cast<UActorComponent>(O)->GetOwner())
	{
		O = Cast<UActorComponent>(O)->GetOwner(); // a script's self stands for its actor
		F = FindFunctionNamed(O->GetClass(), Name);
	}
	if (!F) return Fail(P, FString::Printf(TEXT("call: %s has no function %s"), *O->GetClass()->GetName(), *Name));
	return Invoke(SUB, O, F, Args + 2, N - 2, Out);
}

PLISP_HOST(CallStatic)
{
	UClass* C = N >= 2 ? FindClassNamed(ToName(P, Args[0])) : nullptr;
	if (!C) return Fail(P, TEXT("call-static: no such class"));
	const FString Name = ToName(P, Args[1]);
	UFunction* F = FindFunctionNamed(C, Name);
	if (!F) return Fail(P, FString::Printf(TEXT("call-static: %s has no function %s"), *C->GetName(), *Name));
	// An instance function would run on the class default object, which outlives Play and shapes every spawn.
	if (!F->HasAnyFunctionFlags(FUNC_Static))
		return Fail(P, FString::Printf(TEXT("call-static: %s.%s is not static; call it on an object with ue/call"), *C->GetName(), *Name));
	return Invoke(SUB, C->GetDefaultObject(), F, Args + 2, N - 2, Out);
}

PLISP_HOST(Get)
{
	UObject* O = N >= 2 ? ToObject(SUB, Args[0]) : nullptr;
	if (!O) return PLISP_OK;
	FProperty* Prop = FindPropertyNamed(O->GetClass(), ToName(P, Args[1]));
	if (!Prop && O->IsA<UPlispComponent>() && Cast<UActorComponent>(O)->GetOwner())
	{
		O = Cast<UActorComponent>(O)->GetOwner();
		Prop = FindPropertyNamed(O->GetClass(), ToName(P, Args[1]));
	}
	if (!Prop) return Fail(P, FString::Printf(TEXT("get: %s has no property %s"), *O->GetClass()->GetName(), *ToName(P, Args[1])));
	return ToPlispProp(SUB, Prop, Prop->ContainerPtrToValuePtr<void>(O), Out) ? PLISP_OK : Fail(P, TEXT("get: this property type does not cross yet"));
}

PLISP_HOST(Set)
{
	UObject* O = N >= 3 ? ToObject(SUB, Args[0]) : nullptr;
	if (!O) return PLISP_OK;
	FProperty* Prop = FindPropertyNamed(O->GetClass(), ToName(P, Args[1]));
	if (!Prop && O->IsA<UPlispComponent>() && Cast<UActorComponent>(O)->GetOwner())
	{
		O = Cast<UActorComponent>(O)->GetOwner();
		Prop = FindPropertyNamed(O->GetClass(), ToName(P, Args[1]));
	}
	if (!Prop) return Fail(P, FString::Printf(TEXT("set!: %s has no property %s"), *O->GetClass()->GetName(), *ToName(P, Args[1])));
	FString Err;
	return FromPlispProp(SUB, Prop, Prop->ContainerPtrToValuePtr<void>(O), Args[2], Err) ? PLISP_OK
		: Fail(P, FString::Printf(TEXT("set!: %s should be %s"), *Prop->GetName(), *Err));
}

PLISP_HOST(Signal)
{
	// (signal! self "name" [args]): plisp.unreal/emit checked the name and arity. Broadcast after p'lisp returns.
	if (N < 3) return Fail(P, TEXT("signal!: expects self, a name and an argument vector"));
	UObject* O = ToObject(SUB, Args[0]);
	UPlispComponent* C = Cast<UPlispComponent>(O);
	if (!C)
	{
		if (AActor* A = Cast<AActor>(O))
		{
			C = A->FindComponentByClass<UPlispComponent>();
		}
	}
	if (!C) return Fail(P, TEXT("emit: self is not an actor with a p'lisp Script"));
	FPlispSignalArgs Sa;
	size_t Count = 0;
	plisp_count(P, Args[2], &Count);
	for (size_t I = 0; I < Count; ++I)
	{
		plisp_val It = PLISP_NIL;
		plisp_nth(P, Args[2], I, &It);
		UObject* Ob = ToObject(SUB, It);
		plisp_kind K = PLISP_K_NIL;
		plisp_kind_of(P, It, &K);
		Sa.Objects.Add(Ob);
		Sa.Values.Add(Ob ? Ob->GetName()
			: K == PLISP_K_STRING ? ToText(P, It)
			: (K == PLISP_K_KEYWORD || K == PLISP_K_SYMBOL) ? ToName(P, It)
			: ToEdn(P, It));
	}
	SUB->QueueSignal(C, FName(*ToName(P, Args[1])), MoveTemp(Sa));
	return PLISP_OK;
}

#undef SUB
#undef PLISP_HOST

void RegisterHostFunctions(plisp* P, FPlispHost* Sub)
{
	struct FEntry { const char* Name; plisp_fn Fn; };
	const FEntry Entries[] = {
		{"location", Location}, {"set-location!", SetLocation}, {"add-offset!", AddOffset}, {"rotation", Rotation},
		{"dt", Dt}, {"time", Time}, {"sin", Sin}, {"cos", Cos}, {"log", Log},
		{"spawn-mesh", SpawnMesh}, {"destroy", Destroy}, {"find-all", FindAll}, {"component", Component},
		{"call", Call}, {"call-static", CallStatic}, {"get", Get}, {"set!", Set},
		{"key-down?", KeyDown}, {"key-pressed?", KeyPressed}, {"key-released?", KeyReleased},
		{"key-value", KeyValue}, {"mouse-delta", MouseDelta}, {"print", Print},
		{"spawn", Spawn}, {"player", Player}, {"signal!", Signal},
	};
	for (const FEntry& E : Entries)
	{
		if (plisp_register(P, "plisp.unreal", E.Name, E.Fn, Sub) != PLISP_OK)
		{
			UE_LOG(LogPlisp, Error, TEXT("register plisp.unreal/%s: %s"), UTF8_TO_TCHAR(E.Name), UTF8_TO_TCHAR(plisp_error(P)));
		}
	}
}
} // namespace Plisp
