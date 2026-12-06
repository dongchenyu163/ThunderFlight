#pragma once

#include "CoreTypes.h"

class UProceduralMeshComponent;

namespace FlightCoast
{
	// Three consecutive 1,800 cm strips form a scrolling loop along the X axis.
	void BuildStrip(UProceduralMeshComponent& Mesh, int32 Index, int32 Sector = 1);
}
