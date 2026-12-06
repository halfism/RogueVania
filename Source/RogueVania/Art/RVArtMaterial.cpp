#include "Art/RVArtMaterial.h"

#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"

namespace
{
	UMaterialInterface* LoadMat(const TCHAR* Path)
	{
		return LoadObject<UMaterialInterface>(nullptr, Path);
	}
}

namespace RVArtMaterial
{
	bool UseFlat()
	{
		static const bool bFlat = FParse::Param(FCommandLine::Get(), TEXT("rvflat"));
		return bFlat;
	}

	UMaterialInterface* Flat()
	{
		return LoadMat(TEXT("/Game/Materials/M_RVFlat.M_RVFlat"));
	}

	UMaterialInterface* Shaded()
	{
		if (UseFlat())
		{
			return Flat();
		}
		if (UMaterialInterface* Mat = LoadMat(TEXT("/Game/Materials/M_RVShaded.M_RVShaded")))
		{
			return Mat;
		}
		// 材质没建出来也不能让画面空掉：退回平涂。
		return Flat();
	}

	UMaterialInterface* Glow()
	{
		if (UseFlat())
		{
			return nullptr;
		}
		return LoadMat(TEXT("/Game/Materials/M_RVGlow.M_RVGlow"));
	}

	UMaterialInstanceDynamic* MakeShaded(UObject* Outer, const FLinearColor& Tint)
	{
		UMaterialInterface* Base = Shaded();
		if (!Base || !Outer)
		{
			return nullptr;
		}
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Outer);
		if (MID)
		{
			MID->SetVectorParameterValue(TEXT("Tint"), Tint);
		}
		return MID;
	}

	UMaterialInstanceDynamic* MakeFlat(UObject* Outer, const FLinearColor& Tint)
	{
		UMaterialInterface* Base = Flat();
		if (!Base || !Outer)
		{
			return nullptr;
		}
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Outer);
		if (MID)
		{
			MID->SetVectorParameterValue(TEXT("Tint"), Tint);
		}
		return MID;
	}

	UMaterialInstanceDynamic* MakeGlow(UObject* Outer, const FLinearColor& Tint, float Gain)
	{
		UMaterialInterface* Base = Glow();
		if (!Base || !Outer)
		{
			return nullptr;
		}
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Outer);
		if (MID)
		{
			MID->SetVectorParameterValue(TEXT("Tint"), Tint);
			MID->SetScalarParameterValue(TEXT("Gain"), Gain);
		}
		return MID;
	}

	void SetNoShade(UMaterialInstanceDynamic* MID)
	{
		if (!MID)
		{
			return;
		}
		MID->SetScalarParameterValue(TEXT("ShadeHi"), 1.0f);
		MID->SetScalarParameterValue(TEXT("ShadeLo"), 1.0f);
	}

	void SetFog(UMaterialInstanceDynamic* MID, float Amount,
		const FLinearColor& Color, float Start, float Range)
	{
		if (!MID)
		{
			return;
		}
		MID->SetScalarParameterValue(TEXT("FogAmount"), Amount);
		MID->SetVectorParameterValue(TEXT("FogColor"), Color);
		MID->SetScalarParameterValue(TEXT("FogStart"), Start);
		MID->SetScalarParameterValue(TEXT("FogRange"), FMath::Max(1.0f, Range));
	}
}
