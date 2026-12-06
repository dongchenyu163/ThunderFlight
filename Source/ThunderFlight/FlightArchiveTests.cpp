#include "FlightSnapshot.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace
{
constexpr auto ArchiveFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

// Drive the same 60 Hz simulations as the pawn, without a renderer or a disk save slot.
struct FArchiveFlight
{
	FFlightRun Run;
	FFlightFreeMode Free;
	FFlightSnapshot Snapshot;

	void Launch(EThunderFlightMode Mode)
	{
		Snapshot.Seed = 6109;
		Run.Reset(Snapshot.Seed);
		FFlightHangar Hangar;
		Hangar.MakeSlots(Snapshot.Fit, Run.Armory.Slots);
		Run.Armory.ConfigureSortie(Snapshot.Fit.School);
		Run.LaunchSortie(Mode, 1);
		Run.bAutoMain = false;
		Free.ResetSimulation(Snapshot.Seed);
	}

	void Frame(int32 Number)
	{
		constexpr float Dt = 1.f / 60;
		const float Turn = ((Number / 45) % 2 == 0) ? .28f : -.28f;
		Run.SetFireInput(Number >= 30 && Number % 40 < 10, Number % 40 < 6, false);
		if (Number == 65) Run.Evade();
		if (Run.HUD.Mode == EThunderFlightMode::Classic) Run.Step(Dt, {0, Turn}, false);
		else
		{
			FFreeFlightInput Stick;
			Stick.Yaw = Turn;
			Stick.Pitch = .04f;
			Free.Step(Dt, Stick, Run);
		}
	}

	int32 EnemyCount() const { return Run.HUD.Mode == EThunderFlightMode::Classic ? Run.Enemies.Num() : Free.Enemies.Num(); }
	int32 ShotCount() const { return Run.HUD.Mode == EThunderFlightMode::Classic ? Run.Shots.Num() : Free.Shots.Num(); }

	TArray<uint8> Bytes()
	{
		TArray<uint8> Data;
		FMemoryWriter Writer(Data);
		Snapshot.Serialize(Writer, Run, Free);
		if (Writer.IsError()) Data.Reset();
		return Data;
	}

	bool Restore(const TArray<uint8>& Data)
	{
		FMemoryReader Reader(Data);
		Snapshot.Serialize(Reader, Run, Free, [&](EThunderFlightMode Mode, int32 Seed)
		{
			if (Mode == EThunderFlightMode::FreeFlight) Free.ResetSimulation(Seed);
		});
		return !Reader.IsError() && Reader.AtEnd();
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightHangarArchiveTest, "ThunderFlight.Sortie.HangarArchive", ArchiveFlags)
bool FFlightHangarArchiveTest::RunTest(const FString& Parameters)
{
	FFlightArchive Archive;
	auto& Hangar = Archive.Hangar;
	TestTrue(TEXT("Free starter fits its airframe"), Hangar.Problem(Hangar.Fit).IsEmpty());
	FHangarLoadout Fit = Hangar.Fit;
	FHangarLoadout PreviewFit = Fit;
	PreviewFit.Guns[0] = EArmWeapon::Fan;
	FThunderHUDState Preview;
	Preview.bEditing = true;
	Hangar.FillEditor(Preview, PreviewFit, Fit, 2);
	TestTrue(TEXT("Preview shows the equipment delta and the actual fan pattern"), Preview.WeightChange == 2 &&
		Preview.PowerChange == -2 && Preview.FirePreview.Contains(TEXT("18.0°")) && !Preview.HeatPreview.IsEmpty());
	Hangar.FillEditor(Preview, PreviewFit, PreviewFit, 3);
	TestTrue(TEXT("Service compares with its current fit and displays the seeker's lock and cooldown"),
		Preview.WeightChange == 0 && Preview.PowerChange == 0 && Preview.FirePreview.Contains(TEXT("锁定半角")) && Preview.FirePreview.Contains(TEXT("冷却")));
	Hangar.Cycle(Fit, 4, 1);
	TestTrue(TEXT("One physical secondary cannot fill two mounts"), !Hangar.Problem(Fit).IsEmpty());
	Fit.Guns[2] = EArmWeapon::Arc;
	TestTrue(TEXT("Unknown salvage cannot be mounted"), !Hangar.Problem(Fit).IsEmpty());
	TestTrue(TEXT("Recovered weapon is registered once"), !Hangar.RegisterWeapon(EArmWeapon::Arc).IsEmpty() &&
		Hangar.RegisterWeapon(EArmWeapon::Arc).IsEmpty());
	Fit.Skill = 1;
	TestTrue(TEXT("A locked active skill is refused"), !Hangar.Problem(Fit).IsEmpty());
	TestTrue(TEXT("Recovered skill is registered once"), !Hangar.RegisterSkill(1).IsEmpty() && Hangar.RegisterSkill(1).IsEmpty());
	TestTrue(TEXT("Recovered items now form a legal standard fit"), Hangar.Problem(Fit).IsEmpty());
	Hangar.Fit = Fit;
	Fit.bLight = Fit.bVector = true;
	Fit.Modules[1] = 2;
	const auto Over = Hangar.Budget(Fit);
	TestTrue(TEXT("Overweight and overpower block deployment"), Over.Weight > Over.WeightLimit &&
		Over.Power > Over.PowerLimit && !Hangar.Problem(Fit).IsEmpty());
	Hangar.Parts = 44;
	Hangar.Improve(Hangar.Fit, 2);
	Hangar.Improve(Hangar.Fit, 2);
	Hangar.ToggleBranch(Hangar.Fit, 2);
	FFlightGunSlot Slots[3];
	Hangar.MakeSlots(Hangar.Fit, Slots);
	TestTrue(TEXT("Two upgrades spend parts and permanently unlock branch selection"), Slots[0].Rank == 3 &&
		Slots[0].Path == EArmPath::Array && Hangar.Parts == 0);
	Hangar.Presets[1] = Hangar.Fit;
	Hangar.HasPreset[1] = true;
	FArchiveFlight Sortie;
	Sortie.Launch(EThunderFlightMode::Classic);
	Sortie.Run.PendingParts = 19;
	Sortie.Run.TakeHit(1000);
	TestTrue(TEXT("Lethal damage settles half of loose parts"), Sortie.Run.HUD.Phase == EThunderHUDPhase::Defeat && Sortie.Run.SettledParts == 9);
	Hangar.Parts += Sortie.Run.SettledParts;
	TArray<uint8> Data;
	Archive.Encode(Data, 3);
	FFlightArchive Restored;
	if (!TestTrue(TEXT("Profile opens after a defeat"), Restored.Decode(Data))) return false;
	Restored.Hangar.MakeSlots(Restored.Hangar.Fit, Slots);
	TestTrue(TEXT("Death and reload preserve equipped loot, learned skill, Mk, branch, preset and parts"),
		Slots[0].Rank == 3 && Slots[0].Path == EArmPath::Array && Slots[2].Kind == EArmWeapon::Arc &&
		Restored.Hangar.Skills[1] && Restored.Hangar.Fit.Skill == 1 && Restored.Hangar.HasPreset[1] &&
		Restored.Hangar.Presets[1].Guns[2] == EArmWeapon::Arc && Restored.Hangar.Parts == 9);
	Sortie.Launch(EThunderFlightMode::Classic);
	Archive.InFlight = Sortie.Bytes();
	Archive.Encode(Data, 4);
	if (!TestTrue(TEXT("Profile and suspended sortie are one archive generation"), Restored.Decode(Data) &&
		Restored.Revision == 4 && !Restored.InFlight.IsEmpty() && Restored.InFlight == Archive.InFlight)) return false;
	Data[Data.Num() / 2] ^= 0x42;
	TestFalse(TEXT("A corrupted generation fails validation"), Restored.Decode(Data));
	TestTrue(TEXT("Failed decode leaves the last valid profile and sortie intact"), Restored.Revision == 4 &&
		Restored.Hangar.Parts == 9 && Restored.InFlight == Archive.InFlight);
	Data.SetNum(12);
	TestFalse(TEXT("A truncated save is rejected"), Restored.Decode(Data));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightSnapshotReplayTest, "ThunderFlight.Sortie.SnapshotReplay", ArchiveFlags)
bool FFlightSnapshotReplayTest::RunTest(const FString& Parameters)
{
	for (auto Mode : {EThunderFlightMode::Classic, EThunderFlightMode::FreeFlight})
	{
		FArchiveFlight Original, Restored, Menu;
		Original.Launch(Mode);
		const TCHAR* ModeName = Mode == EThunderFlightMode::Classic ? TEXT("Classic") : TEXT("FreeFlight");
		int32 Frame = 0;
		// A firing burst can already have hit or been blocked when the evade button is pressed.
		// Capture a real contact and projectile together, then exercise the evade input.
		while (Frame < 600 && Original.Run.HUD.Phase == EThunderHUDPhase::Flying)
		{
			Original.Frame(Frame++);
			if (Frame == 72)
				AddInfo(FString::Printf(TEXT("%s opening at 1.2 s: enemies=%d shots=%d evade=%.2f"),
					ModeName, Original.EnemyCount(), Original.ShotCount(), Original.Run.EvadeCooldown));
			if (Frame < 72 || !Original.EnemyCount() || !Original.ShotCount()) continue;
			Original.Run.Evade();
			break;
		}
		if (!TestTrue(FString::Printf(TEXT("%s combat checkpoint at frame %d: enemies=%d shots=%d evade=%.2f"), ModeName,
			Frame, Original.EnemyCount(), Original.ShotCount(), Original.Run.EvadeCooldown),
			Original.EnemyCount() > 0 && Original.ShotCount() > 0 && Original.Run.EvadeCooldown > 0)) return false;
		const auto Midfight = Original.Bytes();
		if (!TestTrue(TEXT("Live combat checkpoint round-trips exactly"), Midfight.Num() > 0 &&
			Restored.Restore(Midfight) && Restored.Bytes() == Midfight)) return false;
		const float SampleTime = Original.Run.FlightTime;
		for (int32 End = Frame + 133; Frame < End; ++Frame) { Original.Frame(Frame); Restored.Frame(Frame); }
		if (!TestTrue(TEXT("Identical subsequent inputs preserve the entire simulation and RNG state"),
			Original.Bytes() == Restored.Bytes() && Original.Run.FlightTime > SampleTime + 2.f)) return false;
		// The next real campaign tick opens the standard XP protocol selection.
		Original.Run.HUD.XP = Original.Run.HUD.NextXP;
		Original.Frame(Frame++);
		if (!TestTrue(TEXT("Midfight XP produces a protocol choice"), Original.Run.HUD.Phase == EThunderHUDPhase::Upgrade &&
			Original.Run.HUD.Choices.Num() == 3 && Original.Run.RerollProtocols())) return false;
		const auto Decision = Original.Bytes();
		if (!TestTrue(TEXT("Checkpoint preserves the exact rerolled cards and remaining rerolls"),
			Menu.Restore(Decision) && Menu.Bytes() == Decision && Menu.Run.ProtocolRerolls == 1 &&
			Menu.Run.HUD.Choices[0].Name == Original.Run.HUD.Choices[0].Name)) return false;
		if (!TestTrue(TEXT("The next reroll consumes the same RNG result"), Menu.Run.RerollProtocols() &&
			Original.Run.RerollProtocols() && Menu.Bytes() == Original.Bytes())) return false;
		Original.Run.SelectUpgrade(1);
		Menu.Run.SelectUpgrade(1);
		for (int32 End = Frame + 94; Frame < End; ++Frame) { Original.Frame(Frame); Menu.Frame(Frame); }
		TestTrue(TEXT("Replay remains identical after selecting the restored protocol"), Original.Bytes() == Menu.Bytes());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightShieldModuleTest, "ThunderFlight.Sortie.ShieldModule", ArchiveFlags)
bool FFlightShieldModuleTest::RunTest(const FString& Parameters)
{
	FArchiveFlight Source, Restored;
	Source.Launch(EThunderFlightMode::Classic);
	auto& Run = Source.Run;
	Run.EquipShield(false, true);
	for (int32 I = 0; I < 32; ++I)
	{
		Run.Armory.RollProtocols(Run.Dice, 1);
		if (!TestFalse(TEXT("Recharge is hidden without a shield emitter"), Run.Armory.Rewards.ContainsByPredicate(
			[](const auto& Card){ return Card.Protocol == EFlightProtocol::Recharge; }))) return false;
	}
	Run.EquipShield(true, false);
	TestEqual(TEXT("An emitter first installed in the field starts empty"), Run.Shield, 0.f);
	Run.EquipShield(true, true);
	TestEqual(TEXT("A hangar launch charges the equipped shield"), Run.Shield, FFlightRun::ShieldCapacity);
	bool bSelected = false;
	for (int32 Try = 0; Try < 128 && !bSelected; ++Try)
	{
		Run.Armory.RollProtocols(Run.Dice, 1);
		const int32 Index = Run.Armory.Rewards.IndexOfByPredicate([](const auto& Card){ return Card.Protocol == EFlightProtocol::Recharge; });
		if (Index != INDEX_NONE) bSelected = Run.Armory.ApplyReward(Index);
	}
	if (!TestTrue(TEXT("A mounted emitter unlocks the recharge protocol"), bSelected)) return false;
	Run.TakeHit(20);
	TestTrue(TEXT("The shield absorbs damage before hull"), Run.Shield == 12.f && Run.HUD.HP == 100.f);
	Run.EquipShield(false, false);
	Run.TickCombat(10.f);
	Run.Invincible = 0;
	Run.TakeHit(3);
	TestTrue(TEXT("An unmounted shield is frozen and cannot absorb or recharge"), Run.Shield == 12.f && Run.HUD.HP == 97.f);
	const auto StowedSave = Source.Bytes();
	if (!TestTrue(TEXT("The stowed shield survives loading"), Restored.Restore(StowedSave) &&
		!Restored.Run.Armory.bShieldModule && Restored.Run.Shield == 12.f)) return false;
	Run.EquipShield(true, false);
	Run.TickCombat(5.f);
	TestEqual(TEXT("Refitting never refills the shield or skips the delay"), Run.Shield, 12.f);
	Run.TickCombat(2.f);
	TestEqual(TEXT("Only time after the six-second delay recharges"), Run.Shield, 15.f);
	Run.TickCombat(40.f);
	Run.EquipShield(false, false);
	Run.EquipShield(true, false);
	Run.TickCombat(40.f);
	TestTrue(TEXT("Waiting or refitting cannot exceed one node's twelve-point allowance"),
		Run.Shield == 24.f && Run.ShieldRechargeLeft == 0.f);
	Run.Invincible = 0;
	Run.TakeHit(29.f);
	TestTrue(TEXT("Only excess shield damage passes to hull"), Run.Shield == 0.f && Run.HUD.HP == 92.f);
	for (int32 I = 0; I < 90 && Run.HUD.Phase == EThunderHUDPhase::Flying; ++I)
		Run.TickCampaign(1.f, 0, [](EFlightFoe, float, bool){});
	Run.SelectUpgrade(0);
	Run.ChooseRoute(0);
	TestTrue(TEXT("The next node replenishes only the recharge allowance"), Run.RouteStep == 2 &&
		Run.Shield == 0.f && Run.ShieldRechargeLeft == FFlightRun::ShieldRechargePerNode);
	return true;
}
#endif
