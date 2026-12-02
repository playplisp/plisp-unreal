#include "PlispExports.h"

#include "GameFramework/Actor.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PlispApi.h"
#include "PlispValues.h"

namespace Plisp
{
FString ExportPropName(const FString& Key)
{
	FString Out;
	bool bUp = true;
	for (const TCHAR C : Key)
	{
		if (C == TEXT('-') || C == TEXT('_') || C == TEXT('.') || C == TEXT('/'))
		{
			bUp = true;
		}
		else if (FChar::IsAlnum(C))
		{
			Out.AppendChar(bUp ? FChar::ToUpper(C) : C);
			bUp = false;
		}
	}
	return Out.IsEmpty() ? FString(TEXT("Export")) : Out;
}

#if WITH_EDITOR
static plisp* GReader = nullptr;
static plisp_val GDescribe = PLISP_NIL;
static bool bReaderFailed = false;

static bool OpenReader()
{
	if (GReader)
	{
		return true;
	}
	if (bReaderFailed || !IsLibraryLoaded())
	{
		return false;
	}
	bReaderFailed = true; // until it works
	plisp_config Cfg{5000000, 0};
	if (plisp_open(&Cfg, &GReader) != PLISP_OK)
	{
		GReader = nullptr;
		return false;
	}
	const FString Path = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("PLisp"))->GetBaseDir(),
		TEXT("Resources/Prelude/plisp-exports.plisp"));
	FString Src;
	plisp_val Ignored = PLISP_NIL;
	if (!FFileHelper::LoadFileToString(Src, *Path))
	{
		UE_LOG(LogPlisp, Error, TEXT("cannot read %s"), *Path);
		ShutdownExportReader();
		return false;
	}
	const FTCHARToUTF8 U2(*Src);
	if (plisp_eval(GReader, U2.Get(), U2.Length(), &Ignored) != PLISP_OK
		|| plisp_eval(GReader, "plisp.unreal.exports/describe", 29, &GDescribe) != PLISP_OK)
	{
		UE_LOG(LogPlisp, Error, TEXT("p'lisp export reader: %s"), UTF8_TO_TCHAR(plisp_error(GReader)));
		ShutdownExportReader();
		return false;
	}
	bReaderFailed = false;
	return true;
}

void ShutdownExportReader()
{
	if (GReader)
	{
		plisp_free(GReader);
		GReader = nullptr;
	}
	GDescribe = PLISP_NIL;
}

static bool Num(plisp* P, plisp_val V, double& Out)
{
	plisp_kind K = PLISP_K_NIL;
	plisp_kind_of(P, V, &K);
	if (K == PLISP_K_NIL)
	{
		return false;
	}
	if (K == PLISP_K_INT)
	{
		int64_t I = 0;
		plisp_to_int(P, V, &I);
		Out = static_cast<double>(I);
		return true;
	}
	return ReadDouble(P, V, &Out);
}

static bool IsNil(plisp* P, plisp_val V)
{
	plisp_kind K = PLISP_K_NIL;
	plisp_kind_of(P, V, &K);
	return K == PLISP_K_NIL;
}

static FString NumText(double D)
{
	return FString::SanitizeFloat(D);
}

static bool TypeOf(const FString& Base, const FString& ClassName, EPropertyBagPropertyType& T, const UObject*& Obj)
{
	Obj = nullptr;
	if (Base == TEXT("double")) T = EPropertyBagPropertyType::Double;
	else if (Base == TEXT("int")) T = EPropertyBagPropertyType::Int32;
	else if (Base == TEXT("boolean")) T = EPropertyBagPropertyType::Bool;
	else if (Base == TEXT("string") || Base == TEXT("engine/file")) T = EPropertyBagPropertyType::String;
	else if (Base == TEXT("keyword") || Base == TEXT("enum")) T = EPropertyBagPropertyType::Name;
	else if (Base == TEXT("engine/vector2")) { T = EPropertyBagPropertyType::Struct; Obj = TBaseStructure<FVector2D>::Get(); }
	else if (Base == TEXT("engine/vector3")) { T = EPropertyBagPropertyType::Struct; Obj = TBaseStructure<FVector>::Get(); }
	else if (Base == TEXT("engine/color")) { T = EPropertyBagPropertyType::Struct; Obj = TBaseStructure<FLinearColor>::Get(); }
	else if (Base == TEXT("engine/node"))
	{
		T = EPropertyBagPropertyType::Object;
		UClass* C = ClassName.IsEmpty() ? nullptr : FindClassNamed(ClassName);
		Obj = C && (C->IsChildOf(AActor::StaticClass()) || C->IsChildOf(UActorComponent::StaticClass())) ? C : AActor::StaticClass();
	}
	else if (Base == TEXT("engine/asset"))
	{
		T = EPropertyBagPropertyType::SoftObject;
		UClass* C = ClassName.IsEmpty() ? nullptr : FindClassNamed(ClassName);
		Obj = C ? C : UObject::StaticClass();
	}
	else return false;
	return true;
}

/** A default for one value of a bag (or one item of an array) from the script's literal. */
template <typename FSetter>
static void SetDefault(plisp* P, plisp_val V, EPropertyBagPropertyType T, const UObject* Obj, FSetter&& Set)
{
	if (IsNil(P, V))
	{
		return;
	}
	double D = 0;
	switch (T)
	{
	case EPropertyBagPropertyType::Double: if (Num(P, V, D)) Set.Double(D); break;
	case EPropertyBagPropertyType::Int32: if (Num(P, V, D)) Set.Int((int32)D); break;
	case EPropertyBagPropertyType::Bool: { bool B = false; plisp_to_bool(P, V, &B); Set.Bool(B); break; }
	case EPropertyBagPropertyType::String: Set.String(ToText(P, V)); break;
	case EPropertyBagPropertyType::Name: Set.Name_(FName(*ToName(P, V))); break;
	case EPropertyBagPropertyType::SoftObject: Set.Soft(FSoftObjectPath(ToText(P, V))); break;
	case EPropertyBagPropertyType::Struct:
	{
		double Xs[4] = {0, 0, 0, 1};
		size_t Count = 0;
		plisp_count(P, V, &Count);
		for (size_t I = 0; I < Count && I < 4; ++I)
		{
			plisp_val It = PLISP_NIL;
			plisp_nth(P, V, I, &It);
			Num(P, It, Xs[I]);
		}
		if (Obj == TBaseStructure<FVector2D>::Get()) Set.Struct(FConstStructView::Make(FVector2D(Xs[0], Xs[1])));
		else if (Obj == TBaseStructure<FVector>::Get()) Set.Struct(FConstStructView::Make(FVector(Xs[0], Xs[1], Xs[2])));
		else Set.Struct(FConstStructView::Make(FLinearColor(Xs[0], Xs[1], Xs[2], Count >= 4 ? Xs[3] : 1.0)));
		break;
	}
	default: break;
	}
}

struct FBagSetter
{
	FInstancedPropertyBag& Bag;
	FName Name;
	void Double(double D) { Bag.SetValueDouble(Name, D); }
	void Int(int32 I) { Bag.SetValueInt32(Name, I); }
	void Bool(bool B) { Bag.SetValueBool(Name, B); }
	void String(const FString& S) { Bag.SetValueString(Name, S); }
	void Name_(FName N) { Bag.SetValueName(Name, N); }
	void Soft(const FSoftObjectPath& S) { Bag.SetValueSoftPath(Name, S); }
	void Struct(FConstStructView S) { Bag.SetValueStruct(Name, S); }
};

struct FArraySetter
{
	FPropertyBagArrayRef& A;
	int32 Index;
	void Double(double D) { A.SetValueDouble(Index, D); }
	void Int(int32 I) { A.SetValueInt32(Index, I); }
	void Bool(bool B) { A.SetValueBool(Index, B); }
	void String(const FString& S) { A.SetValueString(Index, S); }
	void Name_(FName N) { A.SetValueName(Index, N); }
	void Soft(const FSoftObjectPath& S) { A.SetValueSoftPath(Index, S); }
	void Struct(FConstStructView S) { A.SetValueStruct(Index, S); }
};

bool ReadExports(const FString& Src, FInstancedPropertyBag& OutDefaults, TArray<FPlispExportInfo>& OutInfo,
	TArray<FString>& OutErrors)
{
	check(IsInGameThread());
	if (!OpenReader())
	{
		return false;
	}
	plisp* P = GReader;
	const plisp_frame F = plisp_frame_push(P);
	const FTCHARToUTF8 U(*Src);
	plisp_val Arg = PLISP_NIL, Rows = PLISP_NIL;
	plisp_string(P, U.Get(), U.Length(), &Arg);
	if (plisp_call(P, GDescribe, &Arg, 1, &Rows) != PLISP_OK)
	{
		OutErrors.Add(UTF8_TO_TCHAR(plisp_error(P)));
		plisp_frame_pop(P, F);
		return false; // the file doesn't read (often a save mid-edit): keep the panel as it is
	}

	struct FRow { FPlispExportInfo Info; EPropertyBagPropertyType T; const UObject* Obj; bool bArray; plisp_val Default; };
	TArray<FRow> Got;
	bool bSchemaError = false;
	TArray<FPropertyBagPropertyDesc> Descs;
	size_t N = 0;
	plisp_count(P, Rows, &N);
	for (size_t I = 0; I < N; ++I)
	{
		plisp_val Row = PLISP_NIL, C[10];
		plisp_nth(P, Rows, I, &Row);
		for (size_t K = 0; K < 10; ++K)
		{
			C[K] = PLISP_NIL;
			plisp_nth(P, Row, K, &C[K]);
		}
		const FString Key = ToText(P, C[0]);
		if (!IsNil(P, C[9]))
		{
			OutErrors.Add(ToText(P, C[9]));
			bSchemaError = true;
			continue;
		}
		FString Kind = ToText(P, C[1]);
		const bool bArray = Kind.StartsWith(TEXT("vector:"));
		const FString Base = bArray ? Kind.Mid(7) : Kind;
		EPropertyBagPropertyType T;
		const UObject* Obj = nullptr;
		if (!TypeOf(Base, IsNil(P, C[6]) ? FString() : ToText(P, C[6]), T, Obj))
		{
			OutErrors.Add(FString::Printf(TEXT("%s: Unreal's Details panel can't show %s yet"), *Key, *Kind));
			continue;
		}
		FRow R{{FName(*ExportPropName(Key)), Key, Kind, {}}, T, Obj, bArray, C[7]};
		size_t No = 0;
		if (!IsNil(P, C[5]) && plisp_count(P, C[5], &No) == PLISP_OK)
		{
			for (size_t J = 0; J < No; ++J)
			{
				plisp_val O = PLISP_NIL;
				plisp_nth(P, C[5], J, &O);
				R.Info.Options.Add(ToText(P, O));
			}
		}
		if (Got.ContainsByPredicate([&](const FRow& X) { return X.Info.Prop == R.Info.Prop; }))
		{
			OutErrors.Add(FString::Printf(TEXT("%s: another export has the same Details-panel name %s"), *Key, *R.Info.Prop.ToString()));
			continue;
		}
		FPropertyBagPropertyDesc D = bArray ? FPropertyBagPropertyDesc(R.Info.Prop, EPropertyBagContainerType::Array, T, Obj)
			: FPropertyBagPropertyDesc(R.Info.Prop, T, Obj);
		// Same name, same ID: MigrateToNewBagStruct matches by ID, so a reload keeps the values you set.
		D.ID = FGuid::NewDeterministicGuid(R.Info.Prop.ToString());
#if WITH_EDITORONLY_DATA
		double X = 0;
		if (Num(P, C[2], X))
		{
			D.MetaData.Add(FPropertyBagPropertyDescMetaData(TEXT("ClampMin"), NumText(X)));
			D.MetaData.Add(FPropertyBagPropertyDescMetaData(TEXT("UIMin"), NumText(X)));
		}
		if (Num(P, C[3], X))
		{
			D.MetaData.Add(FPropertyBagPropertyDescMetaData(TEXT("ClampMax"), NumText(X)));
			D.MetaData.Add(FPropertyBagPropertyDescMetaData(TEXT("UIMax"), NumText(X)));
		}
		if (Num(P, C[4], X))
		{
			D.MetaData.Add(FPropertyBagPropertyDescMetaData(TEXT("Delta"), NumText(X)));
		}
		FString Tip = IsNil(P, C[8]) ? FString() : ToText(P, C[8]);
		if (R.Info.Options.Num() > 0)
		{
			Tip += (Tip.IsEmpty() ? TEXT("") : TEXT("\n")) + FString(TEXT("One of: ")) + FString::Join(R.Info.Options, TEXT(", "));
		}
		Tip += (Tip.IsEmpty() ? TEXT("") : TEXT("\n")) + FString::Printf(TEXT("p'lisp export :%s"), *Key);
		D.MetaData.Add(FPropertyBagPropertyDescMetaData(TEXT("ToolTip"), Tip));
#endif
		Descs.Add(D);
		Got.Add(MoveTemp(R));
	}
	if (bSchemaError)
	{
		// A schema that doesn't parse is usually mid-edit: keep the panel (and the values you set) until it does.
		plisp_frame_pop(P, F);
		return false;
	}

	OutDefaults.Reset();
	OutDefaults.AddProperties(Descs);
	for (const FRow& R : Got)
	{
		if (!R.bArray)
		{
			SetDefault(P, R.Default, R.T, R.Obj, FBagSetter{OutDefaults, R.Info.Prop});
			continue;
		}
		auto Ref = OutDefaults.GetMutableArrayRef(R.Info.Prop);
		size_t Count = 0;
		if (!Ref.HasValue() || IsNil(P, R.Default) || plisp_count(P, R.Default, &Count) != PLISP_OK)
		{
			continue;
		}
		FPropertyBagArrayRef& A = Ref.GetValue();
		A.AddValues((int32)Count);
		for (size_t J = 0; J < Count; ++J)
		{
			plisp_val It = PLISP_NIL;
			plisp_nth(P, R.Default, J, &It);
			SetDefault(P, It, R.T, R.Obj, FArraySetter{A, (int32)J});
		}
	}
	OutInfo.Reset();
	for (const FRow& R : Got)
	{
		OutInfo.Add(R.Info);
	}
	plisp_frame_pop(P, F);
	return true;
}
#endif
} // namespace Plisp
