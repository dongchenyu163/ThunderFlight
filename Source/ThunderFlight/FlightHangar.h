#pragma once

#include "FlightArmory.h"
#include "Serialization/MemoryReader.h"

struct FThunderHUDState;

struct FFlightSaveReader : FMemoryReader
{
	explicit FFlightSaveReader(const TArray<uint8>& Data) : FMemoryReader(Data) { ArMaxSerializeSize = Data.Num(); }
};

// One permanent, individually ranked item per weapon model. A mount refers to that item.
struct FHangarLoadout
{
	bool bLight = false, bVector = false;
	EArmWeapon Guns[3] = {EArmWeapon::Pulse, EArmWeapon::Seeker, EArmWeapon::None};
	int32 Modules[2] = {1, 0}; // Empty, cooling, stabilization, targeting, shield
	int32 Skill = 0;
	EArmAffix School = EArmAffix::Precision;
	void Serialize(FArchive& Ar);
	bool HasModule(int32 Kind) const { return Modules[0] == Kind || Modules[1] == Kind; }
};

struct FHangarBudget
{
	int32 Weight, Power, WeightLimit, PowerLimit;
};

struct FFlightHangar
{
	static constexpr int32 RowCount = 9;
	int32 Parts = 0, Unlocked = 1, Sector = 1;
	int32 Rank[7] = {0, 1, 1, 1, 0, 0, 0};
	EArmPath Branch[7] = {};
	bool Skills[3] = {true, false, false};
	FHangarLoadout Fit, Presets[3];
	bool HasPreset[3] = {};

	static const TCHAR* SkillName(int32 Index);
	static const TCHAR* SchoolName(EArmAffix School);
	FHangarBudget Budget(const FHangarLoadout& Draft) const;
	FString Problem(const FHangarLoadout& Draft) const;
	void Cycle(FHangarLoadout& Draft, int32 Row, int32 Direction) const;
	FString Improve(const FHangarLoadout& Draft, int32 Row);
	FString ToggleBranch(const FHangarLoadout& Draft, int32 Row);
	FString RegisterWeapon(EArmWeapon Kind);
	FString RegisterSkill(int32 Index);
	void FillEditor(FThunderHUDState& HUD, const FHangarLoadout& Draft, const FHangarLoadout& Applied,
		int32 Row, const FFlightArmory* SortieArmory = nullptr) const;
	void MakeSlots(const FHangarLoadout& Draft, FFlightGunSlot (&Out)[3]) const;
	void Serialize(FArchive& Ar);
};

// The profile and an unfinished sortie are one transaction. Alternating slots keep the
// previous valid generation readable if the process stops while writing the next one.
struct FFlightArchive
{
	FFlightHangar Hangar;
	TArray<uint8> InFlight;
	int64 Revision = 0;
	bool Load();
	bool Commit();
	void Encode(TArray<uint8>& Bytes, int64 Generation);
	bool Decode(const TArray<uint8>& Bytes);
};
