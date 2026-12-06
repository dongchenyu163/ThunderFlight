#pragma once

#include "CoreMinimal.h"
#include "FlightArmory.h"

enum class EFlightFoe : uint8;
enum class EFlightRole : uint8 { Pursuit, Charger, Shield, Repair, Flagship, Other };

namespace FlightCombat
{
	constexpr float MaxHeat = 100.f, ResumeHeat = 40.f, StabilizedSpread = .65f;
	inline float LockDot(bool bExtended) { return bExtended ? -.25f : .30f; }
	float MountCooldown(int32 Slot, float BasePeriod);
	float VolleyHeat(int32 Slot, EArmWeapon Weapon, float BasePeriod);
	EFlightRole Role(EFlightFoe Kind, int32 Id);
	bool CoreExposed(float Age);
	bool PulseCrossed(float Age, float Dt, float At);
	int32 FlagshipVolley(float Age, float Dt, bool bRadarDisabled, const float (&TurretHP)[2]);
	const TCHAR* FlagshipWarning(float Age, bool bRadarDisabled, const float (&TurretHP)[2]);
	const TCHAR* Callout(EFlightRole Role);
	// Short line pairs define a consistent symbol in either camera projection.
	TConstArrayView<FVector2D> Emblem(EFlightRole Role);
	void SerializeShot(FArchive& Ar, FFlightShotSpec& Spec);

	template<class T, class Allocator, class Fn>
	void SerializeList(FArchive& Ar, TArray<T, Allocator>& Items, int32 Limit, Fn SerializeOne)
	{
		int32 Count = Items.Num();
		Ar << Count;
		if (Ar.IsError() || Count < 0 || Count > Limit) { Ar.SetError(); return; }
		if (Ar.IsLoading()) Items.SetNum(Count);
		for (T& Item : Items)
		{
			SerializeOne(Item);
			if (Ar.IsError()) return;
		}
	}
}
