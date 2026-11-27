// Copyright KopherBit. All Rights Reserved.

#include "RoadNetMarkingBuilder.h"
#include "CloneRoadNetModule.h"
#include "Algo/Reverse.h"

namespace
{
	using FVec2 = FVector2d;

	const FName KindCrosswalk = TEXT("crosswalk");
	const FName KindGrid = TEXT("grid");
	const FName KindDash = TEXT("white_dash");
	const FName KindParking = TEXT("parking_car");

	/* Dashed kinds: every box is one dash; dashes of the same kind are chained into one dashed line. */
	bool IsDashKind(FName Kind)
	{
		return Kind == KindDash || Kind == TEXT("lane") || Kind == TEXT("yellow_dash");
	}

	/* Paint width of an outline marking (parking space frame), cm. */
	constexpr double OutlineWidth = 10.0;

	/* Points closer than this (cm) are merged. */
	constexpr double WeldDistance = 0.1;
	/* Centre lines are simplified to this tolerance (cm) so they stay easy to edit. */
	constexpr double SimplifyTolerance = 1.0;
	/* Dash chaining: next dash within this distance along the line, this far off it, and this parallel. */
	constexpr double ChainMaxGap = 1500.0;
	constexpr double ChainMaxLateral = 30.0;
	constexpr double ChainMinCos = 0.995;

	FVec2 To2(const FVector& P) { return FVec2(P.X, P.Y); }
	FVec2 Perp(const FVec2& V) { return FVec2(-V.Y, V.X); }

	TArray<FVector> To3(const TArray<FVec2>& In)
	{
		TArray<FVector> Out;
		for (const FVec2& P : In) Out.Add(FVector(P.X, P.Y, 0.0));
		return Out;
	}

	/* Same left-handed winding rule as the surface builder: the face must be visible from DesiredNormal. */
	void AddTri(FRoadNetMeshData& Out, int32 A, int32 B, int32 C, const FVector& DesiredNormal)
	{
		const FVector Cross = FVector::CrossProduct(Out.Verts[B] - Out.Verts[A], Out.Verts[C] - Out.Verts[A]);
		if (FVector::DotProduct(Cross, DesiredNormal) > 0.0) Swap(B, C);
		Out.Tris.Add(A); Out.Tris.Add(B); Out.Tris.Add(C);
	}

	int32 AddVert(FRoadNetMeshData& Out, const FVector& P, const FVector2D& UV, const FColor& Color)
	{
		Out.Verts.Add(P);
		Out.Normals.Add(FVector::UpVector);
		Out.UVs.Add(UV);
		Out.Colors.Add(Color);
		Out.Tangents.Add(FProcMeshTangent(FVector::ForwardVector, false));
		return Out.Verts.Num() - 1;
	}

	// -------------------------------------------------------------------------------------------------------------
	// Polylines
	// -------------------------------------------------------------------------------------------------------------

	/* Drop consecutive duplicates (and, for closed outlines, a repeated closing point). */
	TArray<FVec2> CleanPoints(const TArray<FVector>& In, bool bClosed)
	{
		TArray<FVec2> Out;
		for (const FVector& P : In)
		{
			const FVec2 V = To2(P);
			if (Out.Num() == 0 || FVec2::Distance(Out.Last(), V) > WeldDistance) Out.Add(V);
		}
		if (bClosed)
		{
			while (Out.Num() > 1 && FVec2::Distance(Out[0], Out.Last()) <= WeldDistance) Out.Pop();
		}
		return Out;
	}

	double DistToSegment(const FVec2& P, const FVec2& A, const FVec2& B)
	{
		const FVec2 AB = B - A;
		const double L2 = AB.SizeSquared();
		const double T = (L2 > 0.0) ? FMath::Clamp(FVec2::DotProduct(P - A, AB) / L2, 0.0, 1.0) : 0.0;
		return FVec2::Distance(P, A + AB * T);
	}

	/* Douglas–Peucker. */
	void SimplifyRange(const TArray<FVec2>& P, int32 First, int32 Last, TArray<bool>& Keep)
	{
		double MaxDist = 0.0;
		int32 MaxIndex = -1;
		for (int32 i = First + 1; i < Last; ++i)
		{
			const double D = DistToSegment(P[i], P[First], P[Last]);
			if (D > MaxDist) { MaxDist = D; MaxIndex = i; }
		}
		if (MaxIndex < 0 || MaxDist <= SimplifyTolerance) return;
		Keep[MaxIndex] = true;
		SimplifyRange(P, First, MaxIndex, Keep);
		SimplifyRange(P, MaxIndex, Last, Keep);
	}

	TArray<FVec2> Simplify(const TArray<FVec2>& P)
	{
		if (P.Num() < 3) return P;
		TArray<bool> Keep;
		Keep.Init(false, P.Num());
		Keep[0] = Keep.Last() = true;
		SimplifyRange(P, 0, P.Num() - 1, Keep);
		TArray<FVec2> Out;
		for (int32 i = 0; i < P.Num(); ++i)
		{
			if (Keep[i]) Out.Add(P[i]);
		}
		return Out;
	}

	double PolylineLength(const TArray<FVec2>& P)
	{
		double L = 0.0;
		for (int32 i = 1; i < P.Num(); ++i) L += FVec2::Distance(P[i - 1], P[i]);
		return L;
	}

	/* Parallel polyline at signed distance Off (left of the direction of travel = positive), mitred joints. */
	TArray<FVec2> OffsetPolyline(const TArray<FVec2>& P, double Off)
	{
		const int32 N = P.Num();
		TArray<FVec2> Out;
		Out.Reserve(N);
		for (int32 i = 0; i < N; ++i)
		{
			const FVec2 NPrev = (i > 0) ? Perp((P[i] - P[i - 1]).GetSafeNormal()) : FVec2::ZeroVector;
			const FVec2 NNext = (i + 1 < N) ? Perp((P[i + 1] - P[i]).GetSafeNormal()) : FVec2::ZeroVector;
			FVec2 Miter;
			if (i == 0)          Miter = NNext;
			else if (i + 1 == N) Miter = NPrev;
			else
			{
				Miter = NPrev + NNext;
				if (Miter.SizeSquared() < 1e-6) Miter = NPrev;
				Miter.Normalize();
				Miter /= FMath::Max(FVec2::DotProduct(Miter, NPrev), 0.25);  /* limit spikes on sharp turns */
			}
			Out.Add(P[i] + Miter * Off);
		}
		return Out;
	}

	/* Part of a polyline between arc lengths T0 and T1. */
	TArray<FVec2> SubPolyline(const TArray<FVec2>& P, double T0, double T1)
	{
		TArray<FVec2> Out;
		double Acc = 0.0;
		for (int32 i = 1; i < P.Num(); ++i)
		{
			const double SegLen = FVec2::Distance(P[i - 1], P[i]);
			const double S0 = Acc;
			const double S1 = Acc + SegLen;
			Acc = S1;
			if (S1 < T0 || SegLen <= 0.0) continue;
			if (S0 > T1) break;
			const auto At = [&](double T) { return FMath::Lerp(P[i - 1], P[i], FMath::Clamp((T - S0) / SegLen, 0.0, 1.0)); };
			if (Out.Num() == 0) Out.Add(At(FMath::Max(T0, S0)));
			const FVec2 End = At(FMath::Min(T1, S1));
			if (FVec2::Distance(Out.Last(), End) > WeldDistance) Out.Add(End);
		}
		return Out;
	}

	/* Painted ribbon of width W along Q as an export box: left side forward, right side back; UV U = metres along,
	   V = metres across. */
	FRoadNetMarkingBox MakeRibbonBox(const TArray<FVec2>& Q, double W, double Z)
	{
		const TArray<FVec2> L = OffsetPolyline(Q, W * 0.5);
		const TArray<FVec2> R = OffsetPolyline(Q, -W * 0.5);
		TArray<double> S;
		S.Add(0.0);
		for (int32 i = 1; i < Q.Num(); ++i) S.Add(S.Last() + FVec2::Distance(Q[i - 1], Q[i]));

		FRoadNetMarkingBox Box;
		for (int32 i = 0; i < Q.Num(); ++i)
		{
			Box.Points.Add(FVector(L[i].X, L[i].Y, Z));
			Box.UVs.Add(FVector2D(S[i] / 100.0, 0.0));
		}
		for (int32 i = Q.Num() - 1; i >= 0; --i)
		{
			Box.Points.Add(FVector(R[i].X, R[i].Y, Z));
			Box.UVs.Add(FVector2D(S[i] / 100.0, W / 100.0));
		}
		return Box;
	}

	/* Centre line of an export ribbon (point i faces point N-1-i) and its average width. */
	bool RibbonCentre(const FRoadNetMarkingBox& Box, TArray<FVec2>& OutCentre, double& OutWidth)
	{
		const int32 N = Box.Points.Num();
		if (N < 4 || (N % 2) != 0) return false;
		OutCentre.Reset();
		double WidthSum = 0.0;
		for (int32 i = 0; i < N / 2; ++i)
		{
			const FVec2 A = To2(Box.Points[i]);
			const FVec2 B = To2(Box.Points[N - 1 - i]);
			OutCentre.Add((A + B) * 0.5);
			WidthSum += FVec2::Distance(A, B);
		}
		OutWidth = WidthSum / (N / 2);
		return true;
	}

	// -------------------------------------------------------------------------------------------------------------
	// Polygons
	// -------------------------------------------------------------------------------------------------------------

	/* Keep the part of Poly where Dot(N, p) >= D (Sutherland–Hodgman, one plane). */
	TArray<FVec2> ClipHalf(const TArray<FVec2>& Poly, const FVec2& N, double D)
	{
		TArray<FVec2> Out;
		const int32 Num = Poly.Num();
		for (int32 i = 0; i < Num; ++i)
		{
			const FVec2& A = Poly[i];
			const FVec2& B = Poly[(i + 1) % Num];
			const double DA = FVec2::DotProduct(N, A) - D;
			const double DB = FVec2::DotProduct(N, B) - D;
			if (DA >= 0.0) Out.Add(A);
			if ((DA >= 0.0) != (DB >= 0.0)) Out.Add(A + (B - A) * (DA / (DA - DB)));
		}
		return Out;
	}

	void Range(const TArray<FVec2>& Poly, const FVec2& Dir, double& OutMin, double& OutMax)
	{
		OutMin = TNumericLimits<double>::Max();
		OutMax = TNumericLimits<double>::Lowest();
		for (const FVec2& P : Poly)
		{
			const double D = FVec2::DotProduct(P, Dir);
			OutMin = FMath::Min(OutMin, D);
			OutMax = FMath::Max(OutMax, D);
		}
	}

	bool FillPolygon(const TArray<FVec2>& Poly, double Z, const FColor& Color, FRoadNetMeshData& Out)
	{
		if (Poly.Num() < 3) return false;
		return RoadNetSurfaceMeshBuilder::BuildPolygon(To3(Poly), static_cast<float>(Z), false, FVector::ZeroVector, Color, Out);
	}

	/* Export ribbon box → mesh (strip between facing points). */
	void BuildRibbonMesh(const FRoadNetMarkingBox& Box, double Z, const FColor& Color, FRoadNetMeshData& Out)
	{
		const int32 N = Box.Points.Num();
		const int32 Base = Out.Verts.Num();
		for (int32 i = 0; i < N; ++i)
		{
			const FVector& P = Box.Points[i];
			AddVert(Out, FVector(P.X, P.Y, Z), Box.UVs.IsValidIndex(i) ? Box.UVs[i] : FVector2D::ZeroVector, Color);
		}
		for (int32 i = 0; i < N / 2 - 1; ++i)
		{
			AddTri(Out, Base + i, Base + i + 1, Base + N - 2 - i, FVector::UpVector);
			AddTri(Out, Base + i, Base + N - 2 - i, Base + N - 1 - i, FVector::UpVector);
		}
	}

	FVec2 SafeAxis(const FVector2D& Axis)
	{
		const FVec2 A(Axis.X, Axis.Y);
		return A.SizeSquared() > 1e-8 ? A.GetSafeNormal() : FVec2(1.0, 0.0);
	}

	FVec2 StripeRepeatDir(const FRoadNetMarkingShape& Shape)
	{
		const FVec2 A = SafeAxis(Shape.Axis);
		return Shape.Crosswalk.bFlipStripes ? Perp(A) : A;
	}

	int32 FitCount(double Length, double Width, double Gap)
	{
		return FMath::Max(0, FMath::FloorToInt32((Length + Gap) / FMath::Max(Width + Gap, 1.0)));
	}

	// -------------------------------------------------------------------------------------------------------------
	// Shapes
	// -------------------------------------------------------------------------------------------------------------

	void LineBoxes(const FRoadNetMarkingShape& Shape, double Z, TArray<FRoadNetMarkingBox>& Out)
	{
		const TArray<FVec2> C = CleanPoints(Shape.Points, false);
		if (C.Num() < 2) return;

		const FRoadNetLineSetting& L = Shape.Line;
		const int32 Count = FMath::Clamp(L.LineCount, 1, 4);
		for (int32 k = 0; k < Count; ++k)
		{
			const double Off = (k - (Count - 1) * 0.5) * L.LineSpacing;
			const TArray<FVec2> P = FMath::IsNearlyZero(Off) ? C : OffsetPolyline(C, Off);
			if (!L.bDashed)
			{
				Out.Add(MakeRibbonBox(P, L.Width, Z));
				continue;
			}
			const double Total = PolylineLength(P);
			const double Period = FMath::Max<double>(L.DashLength + L.DashGap, 1.0);
			for (double T = 0.0; T < Total - 1.0; T += Period)
			{
				const TArray<FVec2> Dash = SubPolyline(P, T, FMath::Min<double>(T + L.DashLength, Total));
				if (Dash.Num() >= 2) Out.Add(MakeRibbonBox(Dash, L.Width, Z));
			}
		}
	}

	bool BuildCrosswalk(const FRoadNetMarkingShape& Shape, double PaintZ, const FColor& PaintColor, const FColor& BaseColor,
		FRoadNetMeshData& OutPaint, FRoadNetMeshData& OutBase, int32& OutDropped)
	{
		const TArray<FVec2> Poly = CleanPoints(Shape.Points, true);
		if (Poly.Num() < 3) return false;

		const FRoadNetCrosswalkSetting& S = Shape.Crosswalk;
		double StripeZ = PaintZ;
		if (S.bBase)
		{
			FillPolygon(Poly, PaintZ, BaseColor, OutBase);
			StripeZ += RoadNetMarkingBuilder::BaseLift;
		}

		/* Stripes: bands across RepeatDir, centred on the base, each clipped to the base and shortened by the margin
		   at both ends (along RunDir). Stripes outside the base are dropped. */
		const FVec2 R = StripeRepeatDir(Shape);
		const FVec2 Run = Perp(R);
		double RMin, RMax;
		Range(Poly, R, RMin, RMax);

		const double W = S.StripeWidth;
		const double G = S.StripeGap;
		const double M = S.SideMargin;
		const int32 Count = (S.StripeCount > 0) ? S.StripeCount : FitCount(RMax - RMin, W, G);
		const double Start = (RMin + RMax) * 0.5 - (Count * W + (Count - 1) * G) * 0.5;

		for (int32 k = 0; k < Count; ++k)
		{
			const double R0 = Start + k * (W + G);
			const TArray<FVec2> Band = ClipHalf(ClipHalf(Poly, R, R0), -R, -(R0 + W));
			if (Band.Num() < 3) { ++OutDropped; continue; }

			double A, B;
			Range(Band, Run, A, B);
			if (B - A <= 2.0 * M + 1.0) { ++OutDropped; continue; }

			const TArray<FVec2> Stripe = ClipHalf(ClipHalf(Band, Run, A + M), -Run, -(B - M));
			if (!FillPolygon(Stripe, StripeZ, PaintColor, OutPaint)) ++OutDropped;
		}
		return !OutPaint.IsEmpty() || !OutBase.IsEmpty();
	}

	bool BuildGrid(const FRoadNetMarkingShape& Shape, double PaintZ, const FColor& Color, FRoadNetMeshData& Out)
	{
		TArray<FVec2> Poly = CleanPoints(Shape.Points, true);
		if (Poly.Num() < 3) return false;

		double Area2 = 0.0;
		for (int32 i = 0; i < Poly.Num(); ++i)
		{
			const FVec2& A = Poly[i];
			const FVec2& B = Poly[(i + 1) % Poly.Num()];
			Area2 += A.X * B.Y - B.X * A.Y;
		}
		if (Area2 < 0.0) Algo::Reverse(Poly);   /* CCW → the left side of every edge is inside */

		const double LW = Shape.Grid.LineWidth;
		const double Spacing = Shape.Grid.Spacing;

		/* Frame: one strip per edge, from the edge inwards. */
		for (int32 i = 0; i < Poly.Num(); ++i)
		{
			const FVec2& A = Poly[i];
			const FVec2& B = Poly[(i + 1) % Poly.Num()];
			const FVec2 In = Perp((B - A).GetSafeNormal()) * LW;
			const FVec2 Q[4] = { A, B, B + In, A + In };
			int32 Idx[4];
			for (int32 j = 0; j < 4; ++j) Idx[j] = AddVert(Out, FVector(Q[j].X, Q[j].Y, PaintZ), FVector2D(Q[j].X / 100.0, Q[j].Y / 100.0), Color);
			AddTri(Out, Idx[0], Idx[1], Idx[2], FVector::UpVector);
			AddTri(Out, Idx[0], Idx[2], Idx[3], FVector::UpVector);
		}

		/* Diagonals at ±45° to the axis, spaced evenly, centred, clipped to the outline. */
		const FVec2 A = SafeAxis(Shape.Axis);
		const FVec2 B = Perp(A);
		for (const FVec2& Dir : { (A + B).GetSafeNormal(), (A - B).GetSafeNormal() })
		{
			const FVec2 N = Perp(Dir);
			double CMin, CMax;
			Range(Poly, N, CMin, CMax);
			const double CMid = (CMin + CMax) * 0.5;
			const int32 K = FMath::CeilToInt32((CMax - CMin) * 0.5 / Spacing) + 1;
			for (int32 k = -K; k <= K; ++k)
			{
				const double C = CMid + k * Spacing;
				FillPolygon(ClipHalf(ClipHalf(Poly, N, C - LW * 0.5), -N, -(C + LW * 0.5)), PaintZ, Color, Out);
			}
		}
		return !Out.IsEmpty();
	}

	// -------------------------------------------------------------------------------------------------------------
	// Export → shapes
	// -------------------------------------------------------------------------------------------------------------

	struct FDash
	{
		FString Id;
		FName Kind;
		TArray<FVec2> Centre;
		double Width = 10.0;
		FName Color;
		float Z = 5.0f;

		FVec2 Dir() const { return (Centre.Last() - Centre[0]).GetSafeNormal(); }
		void Reverse() { Algo::Reverse(Centre); }
	};

	/* Extend Chain forward with the closest unused dash continuing it. */
	void ExtendChain(TArray<int32>& Chain, TArray<FDash>& Dashes, TArray<bool>& Used)
	{
		for (;;)
		{
			const FDash& Last = Dashes[Chain.Last()];
			const FVec2 End = Last.Centre.Last();
			const FVec2 U = Last.Dir();
			int32 Best = INDEX_NONE;
			bool bBestReversed = false;
			double BestAlong = ChainMaxGap;
			for (int32 j = 0; j < Dashes.Num(); ++j)
			{
				if (Used[j] || Dashes[j].Kind != Last.Kind) continue;
				for (const bool bReversed : { false, true })
				{
					const FDash& D = Dashes[j];
					const FVec2 Start = bReversed ? D.Centre.Last() : D.Centre[0];
					const FVec2 DDir = bReversed ? -D.Dir() : D.Dir();
					if (FVec2::DotProduct(DDir, U) < ChainMinCos) continue;
					const FVec2 Delta = Start - End;
					const double Along = FVec2::DotProduct(Delta, U);
					const double Lateral = FMath::Abs(FVec2::CrossProduct(U, Delta));
					if (Along >= -1.0 && Along <= BestAlong && Lateral <= ChainMaxLateral)
					{
						Best = j;
						bBestReversed = bReversed;
						BestAlong = Along;
					}
				}
			}
			if (Best == INDEX_NONE) return;
			if (bBestReversed) Dashes[Best].Reverse();
			Used[Best] = true;
			Chain.Add(Best);
		}
	}

	double Median(TArray<double> Values, double Fallback)
	{
		if (Values.Num() == 0) return Fallback;
		Values.Sort();
		return Values[Values.Num() / 2];
	}

	void ChainDashes(TArray<FDash>& Dashes, TArray<FRoadNetMarkingShape>& Out)
	{
		TArray<bool> Used;
		Used.Init(false, Dashes.Num());
		for (int32 i = 0; i < Dashes.Num(); ++i)
		{
			if (Used[i]) continue;
			Used[i] = true;
			TArray<int32> Chain = { i };
			ExtendChain(Chain, Dashes, Used);
			/* ...and backwards: flip the chain, extend, flip back. */
			Algo::Reverse(Chain);
			for (const int32 c : Chain) Dashes[c].Reverse();
			ExtendChain(Chain, Dashes, Used);
			Algo::Reverse(Chain);
			for (const int32 c : Chain) Dashes[c].Reverse();

			/* The pattern starts with a full dash at the first point: keep a short (cut) dash at the end. */
			if (Chain.Num() > 1 && PolylineLength(Dashes[Chain[0]].Centre) < PolylineLength(Dashes[Chain.Last()].Centre) - 1.0)
			{
				Algo::Reverse(Chain);
				for (const int32 c : Chain) Dashes[c].Reverse();
			}

			TArray<double> Lengths;
			TArray<double> Gaps;
			TArray<FVec2> Centre;
			FRoadNetMarkingShape Shape;
			for (int32 k = 0; k < Chain.Num(); ++k)
			{
				const FDash& D = Dashes[Chain[k]];
				if (k + 1 < Chain.Num() || Chain.Num() == 1) Lengths.Add(PolylineLength(D.Centre));
				if (k > 0) Gaps.Add(FVec2::Distance(Dashes[Chain[k - 1]].Centre.Last(), D.Centre[0]));
				Centre.Append(D.Centre);
				Shape.SourceIds.AddUnique(D.Id);
			}

			const FDash& First = Dashes[Chain[0]];
			Shape.Id = First.Id;
			Shape.Kind = First.Kind;
			Shape.Color = First.Color;
			Shape.JsonZ = First.Z;
			Shape.Shape = ERoadNetMarkingShape::Line;
			Shape.Points = To3(Simplify(CleanPoints(To3(Centre), false)));
			Shape.Line.Width = First.Width;
			Shape.Line.bDashed = true;
			Shape.Line.DashLength = Median(Lengths, 450.0);
			Shape.Line.DashGap = Median(Gaps, 650.0);
			Out.Add(MoveTemp(Shape));
		}
	}
}

void RoadNetMarkingBuilder::MakeShapes(const TArray<FRoadNetMarkingData>& Markings, const FRoadNetCrosswalkSetting& CrosswalkDefaults,
	const FRoadNetGridSetting& GridDefaults, TArray<FRoadNetMarkingShape>& OutShapes)
{
	TArray<FDash> Dashes;

	for (const FRoadNetMarkingData& M : Markings)
	{
		if (M.Boxes.Num() == 0) continue;
		const FRoadNetMarkingBox& Box0 = M.Boxes[0];

		FRoadNetMarkingShape Shape;
		Shape.Id = M.Id;
		Shape.SourceIds = { M.Id };
		Shape.Kind = M.Kind;
		Shape.Color = M.Color;
		Shape.JsonZ = Box0.Points.Num() > 0 ? static_cast<float>(Box0.Points[0].Z) : 5.0f;
		Shape.Crosswalk = CrosswalkDefaults;
		Shape.Grid = GridDefaults;

		/* Area markings: the outline is edited, the pattern is generated. */
		if (M.Kind == KindCrosswalk || M.Kind == KindGrid || M.bArea)
		{
			if (M.Boxes.Num() > 1)
			{
				UE_LOG(LogRoadNet, Warning, TEXT("Marking '%s' (%s) has %d boxes — only the first is used."), *M.Id, *M.Kind.ToString(), M.Boxes.Num());
			}
			Shape.Shape = (M.Kind == KindCrosswalk) ? ERoadNetMarkingShape::Crosswalk
				: (M.Kind == KindGrid) ? ERoadNetMarkingShape::Grid
				: (M.Kind == KindParking) ? ERoadNetMarkingShape::Outline : ERoadNetMarkingShape::Fill;
			Shape.Points = Box0.Points;

			/* Axis: first edge (grid) / longer of the first two edges (crosswalk: stripes repeat across the road). */
			if (Box0.Points.Num() >= 4)
			{
				const FVec2 E01 = To2(Box0.Points[1]) - To2(Box0.Points[0]);
				const FVec2 E03 = To2(Box0.Points[3]) - To2(Box0.Points[0]);
				const FVec2 Axis = (Shape.Shape == ERoadNetMarkingShape::Crosswalk && E03.Size() > E01.Size()) ? E03 : E01;
				Shape.Axis = FVector2D(Axis.GetSafeNormal().X, Axis.GetSafeNormal().Y);
			}
			if (Shape.Shape == ERoadNetMarkingShape::Crosswalk && Shape.Crosswalk.StripeCount <= 0)
			{
				Shape.Crosswalk.StripeCount = FitStripeCount(Shape);
			}
			OutShapes.Add(MoveTemp(Shape));
			continue;
		}

		/* Dash segments: collected and chained into dashed lines below. */
		if (IsDashKind(M.Kind))
		{
			for (const FRoadNetMarkingBox& Box : M.Boxes)
			{
				FDash D;
				double Width = 0.0;
				if (!RibbonCentre(Box, D.Centre, Width) || PolylineLength(D.Centre) < WeldDistance) continue;
				D.Id = M.Id;
				D.Kind = M.Kind;
				D.Width = (M.WidthCm > 0.0f) ? M.WidthCm : Width;
				D.Color = M.Color;
				D.Z = Shape.JsonZ;
				Dashes.Add(MoveTemp(D));
			}
			continue;
		}

		/* Lines: centre line of the ribbon; several boxes (double yellow) = parallel lines around their average. */
		TArray<TArray<FVec2>> Centres;
		double Width = 0.0;
		for (const FRoadNetMarkingBox& Box : M.Boxes)
		{
			TArray<FVec2> C;
			double W = 0.0;
			if (!RibbonCentre(Box, C, W)) continue;
			if (Centres.Num() > 0 && C.Num() != Centres[0].Num()) continue;
			Centres.Add(MoveTemp(C));
			Width = W;
		}
		if (Centres.Num() == 0)
		{
			Shape.Shape = ERoadNetMarkingShape::Fill;
			Shape.Points = Box0.Points;
			OutShapes.Add(MoveTemp(Shape));
			continue;
		}

		TArray<FVector> Centre;
		for (int32 i = 0; i < Centres[0].Num(); ++i)
		{
			FVec2 Sum = FVec2::ZeroVector;
			for (const TArray<FVec2>& C : Centres) Sum += C[i];
			Sum /= Centres.Num();
			Centre.Add(FVector(Sum.X, Sum.Y, 0.0));
		}
		Shape.Points = To3(Simplify(CleanPoints(Centre, false)));
		Shape.Shape = ERoadNetMarkingShape::Line;
		Shape.Line.Width = (M.WidthCm > 0.0f) ? M.WidthCm : Width;
		Shape.Line.LineCount = FMath::Clamp(Centres.Num(), 1, 4);
		if (Centres.Num() > 1)
		{
			Shape.Line.LineSpacing = FVec2::Distance(Centres[0][0], Centres.Last()[0]) / (Centres.Num() - 1);
		}
		if (Shape.Points.Num() >= 2) OutShapes.Add(MoveTemp(Shape));
	}

	ChainDashes(Dashes, OutShapes);
}

bool RoadNetMarkingBuilder::BuildShape(const FRoadNetMarkingShape& Shape, float PaintZ, const FColor& PaintColor, const FColor& BaseColor,
	FRoadNetMeshData& OutPaint, FRoadNetMeshData& OutBase, int32* OutDroppedStripes)
{
	int32 Dropped = 0;
	bool bOk = false;
	switch (Shape.Shape)
	{
	case ERoadNetMarkingShape::Line:
	{
		TArray<FRoadNetMarkingBox> Boxes;
		LineBoxes(Shape, PaintZ, Boxes);
		for (const FRoadNetMarkingBox& Box : Boxes) BuildRibbonMesh(Box, PaintZ, PaintColor, OutPaint);
		bOk = !OutPaint.IsEmpty();
		break;
	}
	case ERoadNetMarkingShape::Crosswalk:
		bOk = BuildCrosswalk(Shape, PaintZ, PaintColor, BaseColor, OutPaint, OutBase, Dropped);
		break;
	case ERoadNetMarkingShape::Grid:
		bOk = BuildGrid(Shape, PaintZ, PaintColor, OutPaint);
		break;
	case ERoadNetMarkingShape::Fill:
		bOk = FillPolygon(CleanPoints(Shape.Points, true), PaintZ, PaintColor, OutPaint);
		break;
	case ERoadNetMarkingShape::Outline:
	{
		/* The outline as one closed solid line. */
		FRoadNetMarkingShape Frame = Shape;
		Frame.Shape = ERoadNetMarkingShape::Line;
		Frame.Points = To3(CleanPoints(Shape.Points, true));
		if (Frame.Points.Num() >= 3) Frame.Points.Add(Frame.Points[0]);
		Frame.Line = FRoadNetLineSetting();
		Frame.Line.Width = OutlineWidth;
		TArray<FRoadNetMarkingBox> Boxes;
		LineBoxes(Frame, PaintZ, Boxes);
		for (const FRoadNetMarkingBox& Box : Boxes) BuildRibbonMesh(Box, PaintZ, PaintColor, OutPaint);
		bOk = !OutPaint.IsEmpty();
		break;
	}
	}
	if (OutDroppedStripes != nullptr) *OutDroppedStripes = Dropped;
	return bOk;
}

void RoadNetMarkingBuilder::ShapeToBoxes(const FRoadNetMarkingShape& Shape, float Z, TArray<FRoadNetMarkingBox>& OutBoxes)
{
	if (Shape.Shape == ERoadNetMarkingShape::Line)
	{
		LineBoxes(Shape, Z, OutBoxes);
		return;
	}

	/* Outline with metre UVs in the pattern axes, measured from the first point. */
	const TArray<FVec2> Poly = CleanPoints(Shape.Points, true);
	if (Poly.Num() < 3) return;
	const FVec2 A = SafeAxis(Shape.Axis);
	const FVec2 B = Perp(A);
	FRoadNetMarkingBox Box;
	for (const FVec2& P : Poly)
	{
		Box.Points.Add(FVector(P.X, P.Y, Z));
		Box.UVs.Add(FVector2D(FVec2::DotProduct(P - Poly[0], A) / 100.0, FVec2::DotProduct(P - Poly[0], B) / 100.0));
	}
	OutBoxes.Add(MoveTemp(Box));
}

int32 RoadNetMarkingBuilder::FitStripeCount(const FRoadNetMarkingShape& Shape)
{
	const TArray<FVec2> Poly = CleanPoints(Shape.Points, true);
	if (Poly.Num() < 3) return 0;
	double RMin, RMax;
	Range(Poly, StripeRepeatDir(Shape), RMin, RMax);
	return FitCount(RMax - RMin, Shape.Crosswalk.StripeWidth, Shape.Crosswalk.StripeGap);
}

FVector RoadNetMarkingBuilder::ComputePivot(const TArray<FVector>& Points)
{
	FBox2D Bounds(ForceInit);
	for (const FVector& P : Points) Bounds += FVector2D(P.X, P.Y);
	const FVector2D C = Bounds.bIsValid ? Bounds.GetCenter() : FVector2D::ZeroVector;
	return FVector(C.X, C.Y, 0.0);
}

FName RoadNetMarkingBuilder::SegClassForKind(FName Kind)
{
	static const TMap<FName, FName> Map = {
		{ TEXT("white_dash"),    TEXT("LaneLineDashed") },
		{ TEXT("lane"),          TEXT("LaneLineDashed") },
		{ TEXT("yellow_dash"),   TEXT("YellowLineDashed") },
		{ TEXT("double_white"),  TEXT("DoubleWhiteLine") },
		{ TEXT("edge"),          TEXT("EdgeLine") },
		{ TEXT("moto_line"),     TEXT("MotoLaneLine") },
		{ TEXT("parking_car"),   TEXT("ParkingSpace") },
		{ TEXT("white_solid"),   TEXT("LaneLineSolid") },
		{ TEXT("yellow_solid"),  TEXT("YellowLineSolid") },
		{ TEXT("double_yellow"), TEXT("DoubleYellowLine") },
		{ TEXT("crosswalk"),     TEXT("Crosswalk") },
		{ TEXT("stop"),          TEXT("StopLine") },
		{ TEXT("grid"),          TEXT("CrossHatch") },
		{ TEXT("red_curb"),      TEXT("RedCurb") },
		{ TEXT("yellow_curb"),   TEXT("YellowCurb") },
	};
	const FName* Found = Map.Find(Kind);
	return Found ? *Found : NAME_None;
}
