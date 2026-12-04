#include "Art/RVArtTypes.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RogueVania.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	bool ReadVec(const TArray<TSharedPtr<FJsonValue>>& Arr, FVector& Out)
	{
		if (Arr.Num() < 3)
		{
			return false;
		}
		Out.X = static_cast<float>(Arr[0]->AsNumber());
		Out.Y = static_cast<float>(Arr[1]->AsNumber());
		Out.Z = static_cast<float>(Arr[2]->AsNumber());
		return true;
	}

	bool ParseSpec(const FString& Json, FRVArtSpec& OutSpec)
	{
		TSharedPtr<FJsonObject> Root;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			return false;
		}

		OutSpec.Name = FName(*Root->GetStringField(TEXT("name")));
		OutSpec.Height = static_cast<float>(Root->GetNumberField(TEXT("height")));

		const TSharedPtr<FJsonObject>* PaletteObj = nullptr;
		if (Root->TryGetObjectField(TEXT("palette"), PaletteObj) && PaletteObj)
		{
			for (const auto& Pair : (*PaletteObj)->Values)
			{
				const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
				if (Pair.Value->TryGetArray(Arr) && Arr)
				{
					FVector V;
					if (ReadVec(*Arr, V))
					{
						OutSpec.Palette.Add(FName(*Pair.Key), FLinearColor(V.X, V.Y, V.Z, 1.0f));
					}
				}
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* PartsArr = nullptr;
		if (!Root->TryGetArrayField(TEXT("parts"), PartsArr) || !PartsArr)
		{
			return false;
		}

		for (const TSharedPtr<FJsonValue>& PartValue : *PartsArr)
		{
			const TSharedPtr<FJsonObject> PartObj = PartValue->AsObject();
			if (!PartObj.IsValid())
			{
				continue;
			}

			FRVArtPart Part;
			Part.Id = FName(*PartObj->GetStringField(TEXT("id")));
			FString ParentStr;
			if (PartObj->TryGetStringField(TEXT("parent"), ParentStr))
			{
				Part.Parent = FName(*ParentStr);
			}
			FString ColorStr;
			if (PartObj->TryGetStringField(TEXT("color"), ColorStr))
			{
				Part.ColorRole = FName(*ColorStr);
			}

			const TArray<TSharedPtr<FJsonValue>>* PivotArr = nullptr;
			if (PartObj->TryGetArrayField(TEXT("pivot"), PivotArr) && PivotArr)
			{
				ReadVec(*PivotArr, Part.Pivot);
			}

			const TArray<TSharedPtr<FJsonValue>>* BoxesArr = nullptr;
			if (PartObj->TryGetArrayField(TEXT("boxes"), BoxesArr) && BoxesArr)
			{
				for (const TSharedPtr<FJsonValue>& BoxValue : *BoxesArr)
				{
					const TSharedPtr<FJsonObject> BoxObj = BoxValue->AsObject();
					if (!BoxObj.IsValid())
					{
						continue;
					}
					FRVArtBox Box;
					const TArray<TSharedPtr<FJsonValue>>* CArr = nullptr;
					const TArray<TSharedPtr<FJsonValue>>* SArr = nullptr;
					if (BoxObj->TryGetArrayField(TEXT("c"), CArr) && CArr)
					{
						ReadVec(*CArr, Box.Center);
					}
					if (BoxObj->TryGetArrayField(TEXT("s"), SArr) && SArr)
					{
						ReadVec(*SArr, Box.Size);
					}
					FString RoleStr;
					if (BoxObj->TryGetStringField(TEXT("role"), RoleStr))
					{
						Box.Role = FName(*RoleStr);
					}
					Part.Boxes.Add(Box);
				}
			}

			OutSpec.Parts.Add(Part);
		}

		return OutSpec.Parts.Num() > 0;
	}
}

namespace RVArtLibrary
{
	bool LoadSpec(const FString& SpecName, FRVArtSpec& OutSpec)
	{
		// 同一个 spec 只解析一次
		static TMap<FString, FRVArtSpec> Cache;

		if (const FRVArtSpec* Cached = Cache.Find(SpecName))
		{
			OutSpec = *Cached;
			return true;
		}

		const FString Path = FPaths::ProjectContentDir() / TEXT("Art") / (SpecName + TEXT(".json"));
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *Path))
		{
			UE_LOG(LogRV, Error, TEXT("[RV] art spec not found: %s"), *Path);
			return false;
		}

		FRVArtSpec Spec;
		if (!ParseSpec(Json, Spec))
		{
			UE_LOG(LogRV, Error, TEXT("[RV] art spec parse failed: %s"), *Path);
			return false;
		}

		Cache.Add(SpecName, Spec);
		OutSpec = Spec;
		return true;
	}
}
