// Copyright KopherBit. All Rights Reserved.

#include "RoadNetDriveParser.h"
#include "CloneRoadNetModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	const TCHAR* DriveFormat = TEXT("roadnet-ue5-drive");
	constexpr int32 MaxFormatVersion = 1;

	bool ReadPoint(const TSharedPtr<FJsonValue>& Value, FVector& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Value.IsValid() || !Value->TryGetArray(Arr) || Arr->Num() < 2) return false;
		Out.X = (*Arr)[0]->AsNumber();
		Out.Y = (*Arr)[1]->AsNumber();
		Out.Z = (Arr->Num() > 2) ? (*Arr)[2]->AsNumber() : 0.0;
		return true;
	}

	void ReadIndices(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, TArray<int32>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj->TryGetArrayField(Field, Arr)) return;
		for (const TSharedPtr<FJsonValue>& V : *Arr)
		{
			double N = 0.0;
			if (V.IsValid() && V->TryGetNumber(N)) Out.Add(static_cast<int32>(N));
		}
	}

	/* Optional string field (null → None). */
	FName ReadName(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field)
	{
		FString S;
		return Obj->TryGetStringField(Field, S) && !S.IsEmpty() ? FName(*S) : NAME_None;
	}

	ERoadNetLight ParseLight(const FString& S)
	{
		if (S == TEXT("G")) return ERoadNetLight::Green;
		if (S == TEXT("g")) return ERoadNetLight::GreenYield;
		if (S == TEXT("y") || S == TEXT("Y")) return ERoadNetLight::Yellow;
		return ERoadNetLight::Red;
	}

	/* Numbers are written as raw strings with fixed precision (matches RoadNet Studio's output). */
	TSharedPtr<FJsonValue> MakeNumber(double Value, int32 Decimals)
	{
		const double Scale = FMath::Pow(10.0, Decimals);
		double Rounded = FMath::RoundToDouble(Value * Scale) / Scale;
		if (Rounded == 0.0) Rounded = 0.0;   /* no "-0.0" */
		const FString S = FString::Printf(TEXT("%.*f"), Decimals, Rounded);
		return MakeShared<FJsonValueNumberString>(S);
	}

	template <typename Fn>
	void ForEachObject(const TSharedPtr<FJsonObject>& Root, const TCHAR* Field, Fn&& Callback)
	{
		const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
		if (!Root->TryGetArrayField(Field, Entries)) return;
		for (const TSharedPtr<FJsonValue>& Entry : *Entries)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (Entry.IsValid() && Entry->TryGetObject(Obj)) Callback(*Obj);
		}
	}
}

bool RoadNetDriveParser::LoadFromFile(const FString& FilePath, FRoadNetDriveData& OutData, FString& OutError)
{
	OutData = FRoadNetDriveData();

	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *FilePath))
	{
		OutError = FString::Printf(TEXT("Cannot read file '%s'."), *FilePath);
		return false;
	}

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = FString::Printf(TEXT("'%s' is not valid JSON."), *FilePath);
		return false;
	}

	FString Format;
	Root->TryGetStringField(TEXT("format"), Format);
	if (Format != DriveFormat)
	{
		OutError = FString::Printf(TEXT("Unexpected format '%s' (expected '%s'). Pick the *.drive.ue5.json file."), *Format, DriveFormat);
		return false;
	}

	int32 Version = 0;
	Root->TryGetNumberField(TEXT("format_version"), Version);
	if (Version > MaxFormatVersion)
	{
		UE_LOG(LogRoadNet, Warning, TEXT("format_version %d is newer than supported (%d) — importing anyway."), Version, MaxFormatVersion);
	}

	OutData.SourceFile = FilePath;
	OutData.Version = FRoadNetDriveData::CurrentVersion;
	if (!Root->TryGetStringField(TEXT("project"), OutData.Project) || OutData.Project.IsEmpty())
	{
		OutData.Project = FPaths::GetBaseFilename(FilePath);
	}

	/* turns[] first so waypoints can point at them. */
	TMap<FString, int32> TurnIndex;
	ForEachObject(Root, TEXT("turns"), [&](const TSharedPtr<FJsonObject>& Obj)
	{
		FRoadNetTurn Turn;
		Obj->TryGetStringField(TEXT("id"), Turn.Id);
		Turn.FromLane = ReadName(Obj, TEXT("from_lane"));
		Turn.ToLane = ReadName(Obj, TEXT("to_lane"));
		Turn.Junction = ReadName(Obj, TEXT("junction_id"));
		Turn.Movement = ReadName(Obj, TEXT("movement"));
		Turn.Dir = ReadName(Obj, TEXT("dir"));
		Turn.Signal = ReadName(Obj, TEXT("signal"));
		ReadIndices(Obj, TEXT("waypoints"), Turn.Waypoints);
		TurnIndex.Add(Turn.Id, OutData.Turns.Add(MoveTemp(Turn)));
	});

	/* waypoints[]: ids are their index; out-of-order ids are put in place. */
	ForEachObject(Root, TEXT("waypoints"), [&](const TSharedPtr<FJsonObject>& Obj)
	{
		int32 Id = OutData.Waypoints.Num();
		Obj->TryGetNumberField(TEXT("id"), Id);
		if (Id < 0) return;
		if (Id >= OutData.Waypoints.Num()) OutData.Waypoints.SetNum(Id + 1);

		FRoadNetWaypoint& W = OutData.Waypoints[Id];
		const TSharedPtr<FJsonValue> Loc = Obj->TryGetField(TEXT("location"));
		ReadPoint(Loc, W.Location);
		double Num = 0.0;
		if (Obj->TryGetNumberField(TEXT("yaw"), Num)) W.Yaw = static_cast<float>(Num);
		if (Obj->TryGetNumberField(TEXT("s_cm"), Num)) W.SCm = static_cast<float>(Num);
		if (Obj->TryGetNumberField(TEXT("speed_limit_kmh"), Num) && Num > 0.0) W.SpeedLimitKmh = static_cast<float>(Num);
		Obj->TryGetBoolField(TEXT("is_junction"), W.bJunction);
		W.Lane = ReadName(Obj, TEXT("sumo_lane"));
		FString TurnId;
		if (Obj->TryGetStringField(TEXT("turn"), TurnId))
		{
			if (const int32* T = TurnIndex.Find(TurnId)) W.Turn = *T;
		}
		ReadIndices(Obj, TEXT("next"), W.Next);
		ReadIndices(Obj, TEXT("previous"), W.Previous);
	});

	ForEachObject(Root, TEXT("lanes"), [&](const TSharedPtr<FJsonObject>& Obj)
	{
		FRoadNetLane Lane;
		Obj->TryGetStringField(TEXT("id"), Lane.Id);
		ReadIndices(Obj, TEXT("waypoints"), Lane.Waypoints);
		OutData.Lanes.Add(MoveTemp(Lane));
	});

	/* Drop links to missing waypoints so the graph is safe to walk. */
	const int32 NumWaypoints = OutData.Waypoints.Num();
	for (FRoadNetWaypoint& W : OutData.Waypoints)
	{
		W.Next.RemoveAll([NumWaypoints](int32 I) { return I < 0 || I >= NumWaypoints; });
		W.Previous.RemoveAll([NumWaypoints](int32 I) { return I < 0 || I >= NumWaypoints; });
	}
	for (FRoadNetLane& Lane : OutData.Lanes)
	{
		Lane.Waypoints.RemoveAll([NumWaypoints](int32 I) { return I < 0 || I >= NumWaypoints; });
	}
	for (FRoadNetTurn& Turn : OutData.Turns)
	{
		Turn.Waypoints.RemoveAll([NumWaypoints](int32 I) { return I < 0 || I >= NumWaypoints; });
	}

	ForEachObject(Root, TEXT("signals"), [&](const TSharedPtr<FJsonObject>& Obj)
	{
		FRoadNetSignal Signal;
		Signal.Id = ReadName(Obj, TEXT("id"));
		double Num = 0.0;
		if (Obj->TryGetNumberField(TEXT("offset_s"), Num)) Signal.Offset = static_cast<float>(Num);
		ForEachObject(Obj, TEXT("phases"), [&](const TSharedPtr<FJsonObject>& PhaseObj)
		{
			FRoadNetSignalPhase Phase;
			double Duration = 0.0;
			PhaseObj->TryGetNumberField(TEXT("duration_s"), Duration);
			Phase.Duration = static_cast<float>(Duration);
			const TSharedPtr<FJsonObject>* Lights = nullptr;
			if (PhaseObj->TryGetObjectField(TEXT("lights"), Lights))
			{
				for (const TPair<FString, TSharedPtr<FJsonValue>>& L : (*Lights)->Values)
				{
					Phase.Lights.Add(FName(*L.Key), ParseLight(L.Value.IsValid() ? L.Value->AsString() : FString()));
				}
			}
			if (Phase.Duration > 0.0f) Signal.Phases.Add(MoveTemp(Phase));
		});
		if (!Signal.Id.IsNone()) OutData.Signals.Add(MoveTemp(Signal));
	});

	if (OutData.Waypoints.Num() == 0)
	{
		OutError = FString::Printf(TEXT("'%s' has no waypoints."), *FilePath);
		return false;
	}
	return true;
}

bool RoadNetDriveParser::WriteEdits(const FString& SourceFile, const FString& TargetFile, const FRoadNetDriveData& Data,
	const FRoadNetDriveEdits& Edits, FString& OutError)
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

	const TArray<TSharedPtr<FJsonValue>>* Waypoints = nullptr;
	if (Root->TryGetArrayField(TEXT("waypoints"), Waypoints))
	{
		for (const TSharedPtr<FJsonValue>& Entry : *Waypoints)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!Entry.IsValid() || !Entry->TryGetObject(Obj)) continue;
			int32 Id = INDEX_NONE;
			if (!(*Obj)->TryGetNumberField(TEXT("id"), Id) || !Data.Waypoints.IsValidIndex(Id)) continue;

			const FRoadNetWaypoint& W = Data.Waypoints[Id];
			if (Edits.Locations.Contains(Id))
			{
				(*Obj)->SetArrayField(TEXT("location"), TArray<TSharedPtr<FJsonValue>>{ MakeNumber(W.Location.X, 1), MakeNumber(W.Location.Y, 1), MakeNumber(W.Location.Z, 1) });
			}
			if (Edits.Yaws.Contains(Id)) (*Obj)->SetField(TEXT("yaw"), MakeNumber(W.Yaw, 2));
			if (Edits.Distances.Contains(Id)) (*Obj)->SetField(TEXT("s_cm"), MakeNumber(W.SCm, 1));
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* Lanes = nullptr;
	if (Edits.LaneLengths.Num() > 0 && Root->TryGetArrayField(TEXT("lanes"), Lanes))
	{
		TMap<FString, int32> LaneById;
		for (int32 i = 0; i < Data.Lanes.Num(); ++i) LaneById.Add(Data.Lanes[i].Id, i);
		for (const TSharedPtr<FJsonValue>& Entry : *Lanes)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			FString Id;
			if (!Entry.IsValid() || !Entry->TryGetObject(Obj) || !(*Obj)->TryGetStringField(TEXT("id"), Id)) continue;
			const int32* Index = LaneById.Find(Id);
			if (Index == nullptr || !Edits.LaneLengths.Contains(*Index) || Data.Lanes[*Index].Waypoints.Num() == 0) continue;
			(*Obj)->SetField(TEXT("length_cm"), MakeNumber(Data.Waypoints[Data.Lanes[*Index].Waypoints.Last()].SCm, 1));
		}
	}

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
