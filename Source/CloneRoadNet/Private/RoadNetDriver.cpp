// Copyright KopherBit. All Rights Reserved.

#include "RoadNetDriver.h"

namespace
{
	const FName StateFree = TEXT("Free");
	const FName StateFollow = TEXT("Follow");
	const FName StateRed = TEXT("Red");
	const FName StateYellow = TEXT("Yellow");
	const FName StateJunction = TEXT("Junction");
	const FName StateYield = TEXT("Yield");
	const FName StateBlocked = TEXT("Blocked");

	/* Desired speed when the world reports no limit at all (50 km/h). */
	constexpr float FallbackSpeed = 1389.0f;
}

float URoadNetDefaultDriver::Idm(float V, float V0, float Gap, float LeaderSpeed) const
{
	const float A = MaxAcceleration;
	const float B = ComfortDeceleration;
	float Acc = 1.0f - FMath::Pow(V / FMath::Max(V0, 1.0f), 4.0f);
	if (Gap < UE_BIG_NUMBER)
	{
		const float SStar = MinGap + FMath::Max(0.0f, V * TimeHeadway + V * (V - LeaderSpeed) / (2.0f * FMath::Sqrt(A * B)));
		Acc -= FMath::Square(SStar / FMath::Max(Gap, 1.0f));
	}
	return FMath::Clamp(A * Acc, -MaxDeceleration, A);
}

FName URoadNetDefaultDriver::DecideJunction(const FRoadNetPerception& P, FRoadNetDriveCommand& Out) const
{
	/* Cars queued behind another one just follow it; the first one decides for the junction. */
	if (!P.bJunctionAhead || !P.bFirstInLine) return NAME_None;

	const float V = P.Speed;
	const float Gap = P.StopLineGap;
	/* Reserved and already over the line: committed. */
	if (P.bReserved && Gap <= 0.0f) return NAME_None;

	/* The light is checked until the car is over the line, even with a reservation made while it was green.
	   Drive on only when stopping would need harder than MaxDeceleration braking. */
	FName Reason;
	const bool bCanStop = V * V / (2.0f * FMath::Max(Gap, 1.0f)) <= MaxDeceleration;
	switch (P.Light)
	{
	case ERoadNetLight::Red:
		/* Over the line without a reservation (spawned / pushed there): stop anyway. */
		if (bCanStop || !P.bReserved) Reason = StateRed;
		break;
	case ERoadNetLight::Yellow:
		if (bCanStop && Gap > 0.0f) Reason = StateYellow;
		break;
	default:
		break;
	}

	/* Do not enter a junction we could not leave. */
	if (Reason.IsNone() && P.ExitRoom < P.Length + MinGap) Reason = StateBlocked;

	if (Reason.IsNone() && !P.bReserved)
	{
		if (P.bTurnTaken) Reason = StateJunction;
		else if (P.YieldEta <= YieldTime) Reason = StateYield;
	}

	if (Reason.IsNone())
	{
		/* Committed once braking would get uncomfortable: reserve so conflicting cars wait. */
		if (!P.bReserved && Gap < V * V / (2.0f * ComfortDeceleration) + ReserveDistance) Out.bReserveJunction = true;
	}
	else if (P.bReserved)
	{
		/* Waiting in front of the junction after all (light changed, exit blocked): let others through meanwhile. */
		Out.bReleaseJunction = true;
	}
	return Reason;
}

FRoadNetDriveCommand URoadNetDefaultDriver::Drive_Implementation(const FRoadNetPerception& P)
{
	FRoadNetDriveCommand Out;
	const float V = P.Speed;

	/* Desired speed: the speed limits ahead, reachable with comfortable braking (slows down before curves). */
	float V0 = UE_BIG_NUMBER;
	for (const FVector2D& L : P.SpeedLimits)
	{
		const float Limit = L.Y * SpeedFactor;
		V0 = FMath::Min(V0, FMath::Sqrt(Limit * Limit + 2.0f * ComfortDeceleration * FMath::Max(0.0f, static_cast<float>(L.X))));
	}
	if (V0 >= UE_BIG_NUMBER) V0 = FallbackSpeed * SpeedFactor;

	const FName StopReason = DecideJunction(P, Out);
	/* Stop about a metre before the stop line; already over it → brake as hard as allowed. */
	const float StopGap = StopReason.IsNone() ? UE_BIG_NUMBER : FMath::Max(P.StopLineGap + MinGap - 100.0f, 1.0f);

	const float AccLeader = Idm(V, V0, P.LeaderGap, P.LeaderSpeed);
	const float AccStop = Idm(V, V0, StopGap, 0.0f);
	Out.Acceleration = FMath::Min(AccLeader, AccStop);
	if (!StopReason.IsNone() && AccStop <= AccLeader) Out.State = StopReason;
	else if (P.LeaderGap < 3.0f * (MinGap + V * TimeHeadway)) Out.State = StateFollow;
	else Out.State = StateFree;
	return Out;
}
