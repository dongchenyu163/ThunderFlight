#include "FlightRun.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

namespace
{
constexpr float Frame = 1.f / 60.f;
constexpr EAutomationTestFlags RunFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

void ReachUpgrade(FFlightRun& Run)
{
	Run.HUD.XP = Run.HUD.NextXP + 1;
	Run.Step(Frame, FVector2D::ZeroVector, false);
}

FString ChoiceSignature(const FFlightRun& Run)
{
	FString Signature;
	for (const FThunderHUDChoice& Choice : Run.HUD.Choices)
	{
		Signature += Choice.Name + Choice.Rarity + Choice.Description;
	}
	return Signature;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightUpgradeTest, "ThunderFlight.Run.Upgrades", RunFlags)

bool FFlightUpgradeTest::RunTest(const FString& Parameters)
{
	FFlightRun Run;
	Run.Reset(42);
	Run.Step(Frame, FVector2D(1, 1), false);
	TestEqual(TEXT("Briefing waits for launch"), Run.FlightTime, 0.f);
	Run.Launch();
	ReachUpgrade(Run);
	if (!TestEqual(TEXT("Three choices offered"), Run.HUD.Choices.Num(), 3)) return false;
	TestTrue(TEXT("Upgrade pauses flight"), Run.HUD.Phase == EThunderHUDPhase::Upgrade);
	TestEqual(TEXT("XP carries over"), Run.HUD.XP, 1);
	TestEqual(TEXT("First level earned"), Run.HUD.Level, 2);
	TestTrue(TEXT("Choices have distinct effects"), Run.HUD.Choices[0].Name != Run.HUD.Choices[1].Name
		&& Run.HUD.Choices[1].Name != Run.HUD.Choices[2].Name && Run.HUD.Choices[0].Name != Run.HUD.Choices[2].Name);

	const float PausedAt = Run.FlightTime;
	const FVector2D Position = Run.Player;
	const FString Choices = ChoiceSignature(Run);
	const int32 ShotCount = Run.Shots.Num();
	Run.SelectUpgrade(-1);
	Run.SelectUpgrade(3);
	Run.Step(1.f, FVector2D(1, 1), true);
	TestTrue(TEXT("Invalid selections leave choices open"), Run.HUD.Phase == EThunderHUDPhase::Upgrade && Choices == ChoiceSignature(Run));
	TestEqual(TEXT("Clock pauses"), Run.FlightTime, PausedAt);
	TestTrue(TEXT("Player stays in position"), Run.Player.Equals(Position));
	TestEqual(TEXT("No shots fire during selection"), Run.Shots.Num(), ShotCount);

	for (int32 Unlock = 0; Unlock < 2; ++Unlock)
	{
		if (Unlock > 0) ReachUpgrade(Run);
		const int32 Pick = Run.Armory.Rewards.IndexOfByPredicate([](const FFlightArmReward& Choice)
		{
			return Choice.Type == EArmReward::Install;
		});
		if (!TestTrue(TEXT("Empty slot has an installation offer"), Pick != INDEX_NONE)) return false;
		Run.SelectUpgrade(Pick);
		TestTrue(TEXT("Selection resumes flight"), Run.HUD.Phase == EThunderHUDPhase::Flying && Run.HUD.Choices.IsEmpty());
	}
	TestTrue(TEXT("All three slots can be equipped"), Run.HUD.Weapons.Num() == 3 &&
		!Run.HUD.Weapons.ContainsByPredicate([](const FThunderHUDWeapon& W) { return W.Rank <= 0; }));

	for (int32 Tick = 0; Tick < 20; ++Tick) Run.Step(Frame, FVector2D::ZeroVector, false);
	for (const FFlightGunSlot& Mount : Run.Armory.Slots)
	{
		TestTrue(TEXT("Equipped attack spawns its projectile"), Run.Shots.ContainsByPredicate([&](const FFlightProjectile& Shot) { return Shot.Spec.Kind == Mount.Kind; }));
	}

	TSet<FString> Offers;
	for (int32 Seed = 0; Seed < 16; ++Seed)
	{
		FFlightRun First, Replay;
		First.Reset(Seed);
		Replay.Reset(Seed);
		First.Launch();
		Replay.Launch();
		ReachUpgrade(First);
		ReachUpgrade(Replay);
		TestEqual(TEXT("Same seed reproduces roll"), ChoiceSignature(First), ChoiceSignature(Replay));
		Offers.Add(ChoiceSignature(First));
	}
	TestTrue(TEXT("Different seeds vary the offers"), Offers.Num() > 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightDamageTest, "ThunderFlight.Run.DamageAndRestart", RunFlags)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightImpactTest, "ThunderFlight.Run.CompoundImpact", RunFlags)

bool FFlightImpactTest::RunTest(const FString& Parameters)
{
	FFlightRun Run;
	Run.Reset(35);
	Run.Launch();
	constexpr float Dt = .001f;
	const float Lanes[] = {0, 75, 188, 380};
	for (int32 I = 0; I < UE_ARRAY_COUNT(Lanes); ++I)
	{
		auto& Foe = Run.Enemies.AddDefaulted_GetRef();
		Foe.Id = 100 + I;
		Foe.Pos = FVector2D(0, Lanes[I]);
		Foe.Lane = Lanes[I] - 85 * FMath::Sin(Dt * 1.5f + Foe.Id * .36f);
		Foe.HP = Foe.MaxHP = 100;
		Foe.FireIn = 10;
	}
	FFlightProjectile Bolt{EFlightShot::Lance, FVector2D::ZeroVector, FVector2D(1000, 0), 25.f, 1.f, true};
	Bolt.Spec.Pierce = 1;
	Bolt.Spec.SplashRadius = 90;
	Bolt.Spec.SplashScale = .4f;
	Bolt.Spec.Chain = 1;
	Bolt.Spec.ChainRange = 240;
	Bolt.Spec.ChainScale = .5f;
	Run.Shots.Add(Bolt);
	Run.Step(Dt, FVector2D::ZeroVector, false);
	Run.Step(Dt, FVector2D::ZeroVector, false);
	TestEqual(TEXT("Direct damage only once while intersecting"), Run.Enemies[0].HP, 75.f);
	TestEqual(TEXT("Splash hits the adjacent target"), Run.Enemies[1].HP, 90.f);
	TestEqual(TEXT("Chain reaches the next untouched target"), Run.Enemies[2].HP, 87.5f);
	TestEqual(TEXT("Out-of-range target is unharmed"), Run.Enemies[3].HP, 100.f);
	TestTrue(TEXT("Both blast and arc are visible"), Run.Impacts.Num() == 2 && Run.HUD.LastCritDamage == 25);
	return true;
}

bool FFlightDamageTest::RunTest(const FString& Parameters)
{
	FFlightRun Run;
	Run.Reset(9);
	Run.Launch();
	Run.HUD.Armor = 2;
	auto ReceiveHit = [&]()
	{
		Run.Shots.Add({EFlightShot::Hostile, Run.Player, FVector2D::ZeroVector, 15, 1});
		Run.Step(Frame, FVector2D::ZeroVector, false);
	};
	ReceiveHit();
	TestEqual(TEXT("Armor reduces damage"), Run.HUD.HP, 87.f);
	ReceiveHit();
	TestEqual(TEXT("Brief invulnerability prevents stacked hits"), Run.HUD.HP, 87.f);
	Run.Invincible = 0;
	Run.HUD.HP = 1;
	ReceiveHit();
	TestTrue(TEXT("Lethal hit ends the run"), Run.HUD.Phase == EThunderHUDPhase::Defeat);
	TestEqual(TEXT("Hull health bottoms out"), Run.HUD.HP, 0.f);
	const float StoppedAt = Run.FlightTime;
	Run.Step(1, FVector2D(1, 1), false);
	TestEqual(TEXT("Defeat freezes action"), Run.FlightTime, StoppedAt);
	Run.Reset(10);
	TestTrue(TEXT("Restart restores briefing and health"), Run.HUD.Phase == EThunderHUDPhase::Briefing && Run.HUD.HP == Run.HUD.MaxHP);
	TestTrue(TEXT("Restart clears combat state"), Run.Shots.IsEmpty() && Run.Sparks.IsEmpty() && Run.Enemies.IsEmpty() && Run.HUD.Score == 0);
	Run.Launch();
	TestTrue(TEXT("Fresh sortie begins at wave one"), Run.HUD.Phase == EThunderHUDPhase::Flying && Run.HUD.Wave == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightBossTest, "ThunderFlight.Run.WavesAndVictory", RunFlags)

bool FFlightBossTest::RunTest(const FString& Parameters)
{
	FFlightRun Run;
	Run.Reset(17);
	Run.Launch();
	Run.Invincible = 900.f;
	TSet<int32> Waves;
	int32 Bosses = 0, Refits = 0;
	for (int32 Tick = 0; Tick < 60 * 800 && Run.HUD.Phase != EThunderHUDPhase::Victory; ++Tick)
	{
		if (Run.HUD.Phase == EThunderHUDPhase::Upgrade) Run.SelectUpgrade(0);
		if (Run.HUD.Phase == EThunderHUDPhase::Loadout)
		{
			const int32 CurrentSector = Run.HUD.Sector;
			TestEqual(TEXT("Sector cleared offers three pieces of equipment"), Run.HUD.Choices.Num(), 3);
			Run.SelectUpgrade(Refits++ % 3);
			TestEqual(TEXT("Equipment advances to next sector"), Run.HUD.Sector, CurrentSector + 1);
			TestTrue(TEXT("Enemies and bullets cannot cross refit boundary"), Run.Enemies.IsEmpty() && Run.Shots.IsEmpty());
			// This stationary route fixture isolates progression. Refitting reinstates
			// normal spawn protection; the FullSortie test covers unaided survival.
			Run.Invincible = 900.f;
		}
		Run.Step(Frame, FVector2D::ZeroVector, false);
		Waves.Add(Run.HUD.Sector * 10 + Run.HUD.Wave);
		const FFlightEnemy* Boss = Run.Enemies.FindByPredicate([](const FFlightEnemy& Enemy) { return Enemy.Kind == EFlightFoe::Commander; });
		if (Boss && Bosses < Run.HUD.Sector)
		{
			TestTrue(TEXT("Boss appears on wave three with visible health"), Run.HUD.Wave == 3 && Run.HUD.BossMaxHP > 0);
			Run.Shots.Add({EFlightShot::Pulse, Boss->Pos, FVector2D::ZeroVector, Boss->MaxHP + 1, 1});
			++Bosses;
		}
	}
	TestEqual(TEXT("Played all waves"), Waves.Num(), 12);
	TestEqual(TEXT("Four commanders encountered"), Bosses, 4);
	TestEqual(TEXT("Three sector rewards"), Refits, 3);
	TestTrue(TEXT("Commander defeat awards victory"), Run.HUD.Phase == EThunderHUDPhase::Victory);
	TestEqual(TEXT("Final boss health clears"), Run.HUD.BossHP, 0.f);
	TestTrue(TEXT("Victory awards score and cue"), Run.HUD.Kills > 0 && Run.HUD.Score > 0 && Run.Cues.Contains(EFlightCue::Victory));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightSortieTest, "ThunderFlight.Run.FullSortie", RunFlags)

bool FFlightSortieTest::RunTest(const FString& Parameters)
{
	FFlightRun Run;
	Run.Reset(42);
	Run.Launch();
	for (int32 Tick = 0; Tick < 60 * 750; ++Tick)
	{
		if (Run.HUD.Phase == EThunderHUDPhase::Upgrade)
		{
			const auto& Cards = Run.Armory.Rewards;
			int32 Pick = Cards.IndexOfByPredicate([&](const auto& C){ return C.Type == EArmReward::Install && Run.Armory.Slots[C.Slot].Rank == 0; });
			if (Pick < 0) Pick = Cards.IndexOfByPredicate([](const auto& C){ return C.Type == EArmReward::Evolve; });
			if (Pick < 0) Pick = Cards.IndexOfByPredicate([&](const auto& C){ return C.Type == EArmReward::Affix &&
				(C.Affix == EArmAffix::Blast || (Run.HUD.HP < 65 && C.Affix == EArmAffix::Hull)); });
			Run.SelectUpgrade(FMath::Max(Pick, 0));
		}
		if (Run.HUD.Phase == EThunderHUDPhase::Loadout) Run.SelectUpgrade(0);
		if (Run.HUD.Phase != EThunderHUDPhase::Flying) break;
		const FFlightEnemy* Target = nullptr;
		for (const FFlightEnemy& Foe : Run.Enemies)
		{
			if (Foe.Pos.X > Run.Player.X && (!Target || Foe.Pos.X < Target->Pos.X)) Target = &Foe;
		}
		const double AimY = Target ? Target->Pos.Y : 0.;
		double MoveY = FMath::Clamp((AimY - Run.Player.Y) / 30., -1., 1.);
		for (const FFlightProjectile& Shot : Run.Shots)
		{
			if (Shot.Kind != EFlightShot::Hostile || Shot.Velocity.X >= -1.) continue;
			const double TimeToCross = (Run.Player.X - Shot.Pos.X) / Shot.Velocity.X;
			if (TimeToCross < 0. || TimeToCross > .30) continue;
			const double Offset = Run.Player.Y - (Shot.Pos.Y + TimeToCross * Shot.Velocity.Y);
			if (FMath::Abs(Offset) < 45.)
			{
				MoveY = Offset >= 0. ? 1. : -1.;
				break;
			}
		}
		Run.Step(Frame, FVector2D(0, MoveY), false);
	}
	AddInfo(FString::Printf(TEXT("Seed 42: %.1f s flown, sector %d wave %d, %d kills, LV %d, %.0f hull remaining."),
		Run.FlightTime, Run.HUD.Sector, Run.HUD.Wave, Run.HUD.Kills, Run.HUD.Level, Run.HUD.HP));
	TestTrue(TEXT("Ordinary loadout can complete all waves"), Run.HUD.Phase == EThunderHUDPhase::Victory);
	TestTrue(TEXT("Multiple build decisions earned through combat"), Run.HUD.Level >= 12);
	TestTrue(TEXT("Sustained campaign duration excluding decision screens"), Run.FlightTime >= 240);
	return true;
}
#endif
