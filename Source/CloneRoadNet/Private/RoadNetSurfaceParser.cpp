// Copyright KopherBit. All Rights Reserved.

#include "RoadNetSurfaceParser.h"
#include "CloneRoadNetModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	const TCHAR* BaseFormat = TEXT("roadnet-ue5-base");
	const TCHAR* MarkingFormat = TEXT("roadnet-ue5-marking");
	constexpr int32 FormatVersion = 2;

	/* Read FilePath as JSON and check format / format_version (v2 only). */
	TSharedPtr<FJsonObject> ReadLayer(const FString& FilePath, const TCHAR* ExpectedFormat, FString& OutError)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *FilePath))
		{
			OutError = FString::Printf(TEXT("Cannot read file '%s'."), *FilePath);
			return nullptr;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("'%s' is not valid JSON."), *FilePath);
			return nullptr;
		}
		FString Format;
		Root->TryGetStringField(TEXT("format"), Format);
		if (Format != ExpectedFormat)
		{
			OutError = FString::Printf(TEXT("'%s': format is '%s', expected '%s'."), *FilePath, *Format, ExpectedFormat);
			return nullptr;
		}
		int32 Version = 0;
		Root->TryGetNumberField(TEXT("format_version"), Version);
		if (Version != FormatVersion)
		{
			OutError = FString::Printf(TEXT("'%s': format_version %d — this plugin reads version %d only. Re-export with F7 in RoadNet Studio."),
				*FilePath, Version, FormatVersion);
			return nullptr;
		}
		return Root;
	}

	/* Read a [x, y, z] (z optional) array into a vector. */
	bool ReadPoint(const TSharedPtr<FJsonValue>& Value, FVector& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Value.IsValid() || !Value->TryGetArray(Arr) || Arr->Num() < 2) return false;
		Out.X = (*Arr)[0]->AsNumber();
		Out.Y = (*Arr)[1]->AsNumber();
		Out.Z = (Arr->Num() > 2) ? (*Arr)[2]->AsNumber() : 0.0;
		return true;
	}

	/* reference[] / regions[] entries share the same shape: id, label, points, point_ids. */
	void ReadPolygons(const TSharedPtr<FJsonObject>& Root, const TCHAR* Field, TArray<FRoadNetSurfacePolygon>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
		if (!Root->TryGetArrayField(Field, Entries)) return;

		for (const TSharedPtr<FJsonValue>& Entry : *Entries)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!Entry.IsValid() || !Entry->TryGetObject(Obj)) continue;

			FRoadNetSurfacePolygon Poly;
			(*Obj)->TryGetStringField(TEXT("id"), Poly.Id);
			FString Label;
			(*Obj)->TryGetStringField(TEXT("label"), Label);
			Poly.Label = FName(*Label);

			const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Ids = nullptr;
			(*Obj)->TryGetArrayField(TEXT("point_ids"), Ids);
			if ((*Obj)->TryGetArrayField(TEXT("points"), Points))
			{
				for (int32 i = 0; i < Points->Num(); ++i)
				{
					FVector V;
					if (!ReadPoint((*Points)[i], V)) continue;
					Poly.Points.Add(V);
					/* Ids are index-aligned with points; missing ids stay None (treated like new points). */
					FString PointId;
					if (Ids != nullptr && Ids->IsValidIndex(i)) (*Ids)[i]->TryGetString(PointId);
					Poly.PointIds.Add(PointId.IsEmpty() ? NAME_None : FName(*PointId));
				}
			}

			if (Poly.Points.Num() < 3)
			{
				UE_LOG(LogRoadNet, Warning, TEXT("%s '%s' has fewer than 3 points — skipped."), Field, *Poly.Id);
				continue;
			}
			Out.Add(MoveTemp(Poly));
		}
	}

	/* markings[]: id, kind, color, road, auto, area, width_cm, boxes[{points, uv}]. */
	void ReadMarkings(const TSharedPtr<FJsonObject>& Root, TArray<FRoadNetMarkingData>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
		if (!Root->TryGetArrayField(TEXT("markings"), Entries)) return;

		for (const TSharedPtr<FJsonValue>& Entry : *Entries)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!Entry.IsValid() || !Entry->TryGetObject(Obj)) continue;

			FRoadNetMarkingData M;
			FString Kind, Color;
			(*Obj)->TryGetStringField(TEXT("id"), M.Id);
			(*Obj)->TryGetStringField(TEXT("kind"), Kind);
			(*Obj)->TryGetStringField(TEXT("color"), Color);
			(*Obj)->TryGetStringField(TEXT("road"), M.Road);   /* null → stays empty */
			(*Obj)->TryGetBoolField(TEXT("auto"), M.bAuto);
			(*Obj)->TryGetBoolField(TEXT("area"), M.bArea);
			double Width = 0.0;
			(*Obj)->TryGetNumberField(TEXT("width_cm"), Width);
			M.Kind = FName(*Kind);
			M.Color = FName(*Color);
			M.WidthCm = static_cast<float>(Width);

			const TArray<TSharedPtr<FJsonValue>>* Boxes = nullptr;
			if ((*Obj)->TryGetArrayField(TEXT("boxes"), Boxes))
			{
				for (const TSharedPtr<FJsonValue>& BoxValue : *Boxes)
				{
					const TSharedPtr<FJsonObject>* BoxObj = nullptr;
					if (!BoxValue.IsValid() || !BoxValue->TryGetObject(BoxObj)) continue;

					FRoadNetMarkingBox Box;
					const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
					const TArray<TSharedPtr<FJsonValue>>* UVs = nullptr;
					(*BoxObj)->TryGetArrayField(TEXT("uv"), UVs);
					if ((*BoxObj)->TryGetArrayField(TEXT("points"), Points))
					{
						for (int32 i = 0; i < Points->Num(); ++i)
						{
							FVector P;
							if (!ReadPoint((*Points)[i], P)) continue;
							FVector UV = FVector::ZeroVector;
							if (UVs != nullptr && UVs->IsValidIndex(i)) ReadPoint((*UVs)[i], UV);
							Box.Points.Add(P);
							Box.UVs.Add(FVector2D(UV.X, UV.Y));
						}
					}
					if (Box.Points.Num() >= 3) M.Boxes.Add(MoveTemp(Box));
				}
			}

			if (M.Boxes.Num() == 0)
			{
				UE_LOG(LogRoadNet, Warning, TEXT("marking '%s' has no usable box — skipped."), *M.Id);
				continue;
			}
			Out.Add(MoveTemp(M));
		}
	}

	/* Numbers are written as raw strings with 0.1 cm precision (matches RoadNet Studio's output). */
	TSharedPtr<FJsonValue> MakeNumber(double Value)
	{
		FString S = FString::Printf(TEXT("%.1f"), FMath::RoundToDouble(Value * 10.0) / 10.0);
		if (S == TEXT("-0.0")) S = TEXT("0.0");
		return MakeShared<FJsonValueNumberString>(S);
	}

	/* UVs (metres) keep 3 decimals like the export; trailing zeros trimmed. */
	TSharedPtr<FJsonValue> MakeUVNumber(double Value)
	{
		FString S = FString::SanitizeFloat(FMath::RoundToDouble(Value * 1000.0) / 1000.0);
		if (S == TEXT("-0.0")) S = TEXT("0.0");
		return MakeShared<FJsonValueNumberString>(S);
	}

	/* Replace boxes / width_cm of edited markings, drop removed ones. Returns how many entries were updated. */
	int32 WriteBackMarkings(const TSharedPtr<FJsonObject>& Root, const TMap<FString, const FRoadNetMarkingData*>& Edited,
		const TSet<FString>& Removed)
	{
		const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
		if (!Root->TryGetArrayField(TEXT("markings"), Entries)) return 0;

		int32 Updated = 0;
		TArray<TSharedPtr<FJsonValue>> Kept;
		for (const TSharedPtr<FJsonValue>& Entry : *Entries)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			FString Id;
			if (Entry.IsValid() && Entry->TryGetObject(Obj)) (*Obj)->TryGetStringField(TEXT("id"), Id);
			if (Removed.Contains(Id)) continue;
			Kept.Add(Entry);

			const FRoadNetMarkingData* const* Found = Edited.Find(Id);
			if (Obj == nullptr || Found == nullptr) continue;

			TArray<TSharedPtr<FJsonValue>> Boxes;
			for (const FRoadNetMarkingBox& Box : (*Found)->Boxes)
			{
				TArray<TSharedPtr<FJsonValue>> Points;
				TArray<TSharedPtr<FJsonValue>> UVs;
				for (int32 i = 0; i < Box.Points.Num(); ++i)
				{
					const FVector& P = Box.Points[i];
					const FVector2D UV = Box.UVs.IsValidIndex(i) ? Box.UVs[i] : FVector2D::ZeroVector;
					Points.Add(MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{ MakeNumber(P.X), MakeNumber(P.Y), MakeNumber(P.Z) }));
					UVs.Add(MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{ MakeUVNumber(UV.X), MakeUVNumber(UV.Y) }));
				}
				const TSharedPtr<FJsonObject> BoxObj = MakeShared<FJsonObject>();
				BoxObj->SetArrayField(TEXT("points"), Points);
				BoxObj->SetArrayField(TEXT("uv"), UVs);
				Boxes.Add(MakeShared<FJsonValueObject>(BoxObj));
			}
			if ((*Found)->WidthCm > 0.0f) (*Obj)->SetField(TEXT("width_cm"), MakeNumber((*Found)->WidthCm));
			(*Obj)->SetArrayField(TEXT("boxes"), Boxes);
			++Updated;
		}
		if (Removed.Num() > 0) Root->SetArrayField(TEXT("markings"), Kept);
		return Updated;
	}

	/* Replace points / point_ids of the entries listed in Edited (by id). Returns how many entries were updated. */
	int32 WriteBack(const TSharedPtr<FJsonObject>& Root, const TCHAR* Field, const TMap<FString, const FRoadNetSurfacePolygon*>& Edited)
	{
		const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
		if (!Root->TryGetArrayField(Field, Entries)) return 0;

		int32 Updated = 0;
		for (const TSharedPtr<FJsonValue>& Entry : *Entries)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!Entry.IsValid() || !Entry->TryGetObject(Obj)) continue;

			FString Id;
			(*Obj)->TryGetStringField(TEXT("id"), Id);
			const FRoadNetSurfacePolygon* const* Found = Edited.Find(Id);
			if (Found == nullptr) continue;

			TArray<TSharedPtr<FJsonValue>> Points;
			TArray<TSharedPtr<FJsonValue>> Ids;
			for (int32 i = 0; i < (*Found)->Points.Num(); ++i)
			{
				const FVector& P = (*Found)->Points[i];
				Points.Add(MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{ MakeNumber(P.X), MakeNumber(P.Y), MakeNumber(P.Z) }));
				const FName PointId = (*Found)->PointIds.IsValidIndex(i) ? (*Found)->PointIds[i] : NAME_None;
				Ids.Add(MakeShared<FJsonValueString>(PointId.ToString()));
			}
			(*Obj)->SetArrayField(TEXT("point_ids"), Ids);
			(*Obj)->SetArrayField(TEXT("points"), Points);
			++Updated;
		}
		return Updated;
	}
}

bool RoadNetSurfaceParser::LoadBase(const FString& FilePath, FRoadNetSurfaceData& OutData, FString& OutError)
{
	const TSharedPtr<FJsonObject> Root = ReadLayer(FilePath, BaseFormat, OutError);
	if (!Root.IsValid()) return false;

	OutData.SourceFile = FilePath;
	OutData.Labels.Reset();
	OutData.Polygons.Reset();
	if (!Root->TryGetStringField(TEXT("project"), OutData.Project) || OutData.Project.IsEmpty())
	{
		OutData.Project = FPaths::GetBaseFilename(FilePath);
	}

	const TArray<TSharedPtr<FJsonValue>>* Labels = nullptr;
	if (Root->TryGetArrayField(TEXT("labels"), Labels))
	{
		for (const TSharedPtr<FJsonValue>& Entry : *Labels)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!Entry.IsValid() || !Entry->TryGetObject(Obj)) continue;

			FString Name, Kind, Hex;
			(*Obj)->TryGetStringField(TEXT("name"), Name);
			(*Obj)->TryGetStringField(TEXT("kind"), Kind);
			(*Obj)->TryGetStringField(TEXT("color"), Hex);

			FRoadNetSurfaceLabel Label;
			Label.Name = FName(*Name);
			Label.Kind = FName(*Kind);
			Label.Color = Hex.IsEmpty() ? FColor::White : FColor::FromHex(Hex);
			OutData.Labels.Add(Label);
		}
	}

	ReadPolygons(Root, TEXT("reference"), OutData.Polygons);
	ReadPolygons(Root, TEXT("regions"), OutData.Polygons);
	if (OutData.Polygons.Num() == 0)
	{
		OutError = TEXT("No reference / region polygons found.");
		return false;
	}
	return true;
}

bool RoadNetSurfaceParser::LoadMarking(const FString& FilePath, FRoadNetSurfaceData& OutData, FString& OutError)
{
	const TSharedPtr<FJsonObject> Root = ReadLayer(FilePath, MarkingFormat, OutError);
	if (!Root.IsValid()) return false;

	OutData.MarkingSourceFile = FilePath;
	OutData.MarkingColors.Reset();
	OutData.Markings.Reset();

	const TSharedPtr<FJsonObject>* Colors = nullptr;
	if (Root->TryGetObjectField(TEXT("colors"), Colors))
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Colors)->Values)
		{
			FString Hex;
			if (Pair.Value.IsValid() && Pair.Value->TryGetString(Hex)) OutData.MarkingColors.Add(FName(*Pair.Key), FColor::FromHex(Hex));
		}
	}
	ReadMarkings(Root, OutData.Markings);
	return true;
}

namespace
{
	/* Read SourceFile keeping numbers as text, let Edit change it, save to TargetFile. */
	bool RewriteJson(const FString& SourceFile, const FString& TargetFile, TFunctionRef<void(const TSharedPtr<FJsonObject>&)> Edit, FString& OutError)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *SourceFile))
		{
			OutError = FString::Printf(TEXT("Cannot read source file '%s'."), *SourceFile);
			return false;
		}

		/* Keep numbers as their original text so untouched values are written back byte-identical. */
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Root, FJsonSerializer::EFlags::StoreNumbersAsStrings) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("'%s' is not valid JSON."), *SourceFile);
			return false;
		}

		Edit(Root);

		FString Out;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		if (!FJsonSerializer::Serialize(Root.ToSharedRef(), Writer))
		{
			OutError = TEXT("JSON serialization failed.");
			return false;
		}
		if (!FFileHelper::SaveStringToFile(Out, *TargetFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutError = FString::Printf(TEXT("Cannot write '%s'."), *TargetFile);
			return false;
		}
		return true;
	}
}

bool RoadNetSurfaceParser::WritePolygonEdits(const FString& SourceFile, const FString& TargetFile,
	const TArray<FRoadNetSurfacePolygon>& EditedPolygons, FString& OutError)
{
	TMap<FString, const FRoadNetSurfacePolygon*> ById;
	for (const FRoadNetSurfacePolygon& Poly : EditedPolygons) ById.Add(Poly.Id, &Poly);

	return RewriteJson(SourceFile, TargetFile, [&](const TSharedPtr<FJsonObject>& Root)
	{
		const int32 Updated = WriteBack(Root, TEXT("reference"), ById) + WriteBack(Root, TEXT("regions"), ById);
		if (Updated < ById.Num())
		{
			UE_LOG(LogRoadNet, Warning, TEXT("Export: %d edited polygon(s) have no matching id in '%s' and were not written."),
				ById.Num() - Updated, *SourceFile);
		}
	}, OutError);
}

bool RoadNetSurfaceParser::WriteMarkingEdits(const FString& SourceFile, const FString& TargetFile,
	const TArray<FRoadNetMarkingData>& EditedMarkings, const TSet<FString>& RemovedMarkingIds, FString& OutError)
{
	TMap<FString, const FRoadNetMarkingData*> ById;
	for (const FRoadNetMarkingData& M : EditedMarkings) ById.Add(M.Id, &M);

	return RewriteJson(SourceFile, TargetFile, [&](const TSharedPtr<FJsonObject>& Root)
	{
		const int32 Updated = WriteBackMarkings(Root, ById, RemovedMarkingIds);
		if (Updated < ById.Num())
		{
			UE_LOG(LogRoadNet, Warning, TEXT("Export: %d edited marking(s) have no matching id in '%s' and were not written."),
				ById.Num() - Updated, *SourceFile);
		}
	}, OutError);
}
