#include "FlightGameMode.h"
#include "FlightPawn.h"
#include "ThunderHUD.h"

AFlightGameMode::AFlightGameMode()
{
	DefaultPawnClass = AFlightPawn::StaticClass();
	HUDClass = AThunderHUD::StaticClass();
}
