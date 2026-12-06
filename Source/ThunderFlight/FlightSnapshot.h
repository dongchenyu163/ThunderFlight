#pragma once

#include "FlightHangar.h"
#include "FlightFreeMode.h"

struct FFlightSnapshot
{
	// The active fit can diverge from the saved hangar preset at a service node.
	FHangarLoadout Fit;
	float StowedCooldown[7] = {};
	FString NewItems;
	int32 Seed = 0;
	void Serialize(FArchive& Ar, FFlightRun& Run, FFlightFreeMode& Free,
		TFunction<void(EThunderFlightMode, int32)> RestoreView = {});
};
