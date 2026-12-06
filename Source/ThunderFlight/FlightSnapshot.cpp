#include "FlightSnapshot.h"

void FFlightSnapshot::Serialize(FArchive& Ar, FFlightRun& Run, FFlightFreeMode& Free,
	TFunction<void(EThunderFlightMode, int32)> RestoreView)
{
	auto& H = Run.HUD;
	int32 Version = 1, Current = Run.Dice.GetCurrentSeed();
	Ar << Version;
	if (Version != 1) { Ar.SetError(); return; }
	Ar << Seed << Current << H.Phase << H.Mode << H.Sector << H.Wave << H.SectorCount << H.WaveCount;
	Ar << H.SectorName << H.EncounterName << H.BossName << H.BossHP << H.BossMaxHP;
	Ar << H.HP << H.XP << H.NextXP << H.Level << H.Score << H.Kills << H.Combo << H.BestCombo;
	Ar << H.CritTime << H.ComboTime << H.LastCritDamage << NewItems;
	Fit.Serialize(Ar);
	for (auto& Time : StowedCooldown) Ar << Time;
	// Route cards come from a different generator than armory cards. Keep the exact visible hand.
	int32 Count = H.Choices.Num();
	Ar << Count;
	if (Count < 0 || Count > 3 || H.Sector < 1 || H.Sector > 4 ||
		static_cast<uint8>(H.Phase) > static_cast<uint8>(EThunderHUDPhase::Returned) || static_cast<uint8>(H.Mode) > 1)
	{ Ar.SetError(); return; }
	TArray<FThunderHUDChoice> Choices;
	if (Ar.IsSaving()) Choices = H.Choices; else Choices.SetNum(Count);
	for (auto& C : Choices) Ar << C.Name << C.Description << C.Rarity << C.BuildTag;
	Run.SerializeSortie(Ar);
	Run.Armory.Serialize(Ar);
	Run.SerializeCombat(Ar);
	if (Ar.IsError()) return;
	if (Ar.IsLoading() && RestoreView) RestoreView(H.Mode, Seed);
	if (H.Mode == EThunderFlightMode::FreeFlight) Free.SerializeSimulation(Ar);
	if (Ar.IsLoading() && !Ar.IsError())
	{
		Run.Dice.Initialize(Current);
		Run.Armory.FillHUD(H);
		H.Choices = MoveTemp(Choices);
		H.bSortie = Run.bSortie;
	}
}
