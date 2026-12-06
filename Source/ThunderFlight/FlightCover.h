#pragma once

#include "CoreMinimal.h"

// Finite columns shared by projectile sweeps, sight tests and the visible island mesh.
struct FFlightPillar
{
	FVector2D Center;
	float Radius;
	float Top;
};

namespace FlightCover
{
	constexpr int32 Count = 2;
	FFlightPillar Classic(int32 Index);
	FFlightPillar Airspace(int32 Index, FVector NodeOrigin, FVector2D Heading);
	// Returns 2 for an unobstructed segment, or its first contact in [0, 1].
	double Entry(FVector Start, FVector End, const FFlightPillar& Pillar);
	double ClassicEntry(FVector2D Start, FVector2D End);
	FVector2D Outside(FVector2D Position, const FFlightPillar& Pillar, float Clearance);

	// Faceted rock walls and a lighter cap mark the same footprint in both cameras.
	void Mesh(const FFlightPillar& Pillar, float BaseZ,
		TFunctionRef<void(FVector, FVector, FVector, FColor)> Face);
}
