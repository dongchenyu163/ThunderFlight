#pragma once

#include "CoreTypes.h"

class AActor;
class USceneComponent;
enum class EFlightFoe : uint8;
enum class EFlightNode : uint8;

namespace FlightArt
{
	enum class EAirframe : uint8 { Player, Scout, Gunship, Commander, Relay, Cargo, Ace };
	EAirframe EnemyModel(EFlightFoe Foe, EFlightNode Node);

	// Local +X is the nose, +Y is starboard. The mesh has no gameplay collision.
	void BuildAirframe(AActor& Owner, USceneComponent& Mount, EAirframe Kind);
}
