#include "FlightCombat.h"
#include "FlightFreeMode.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "GameFramework/InputSettings.h"
#include "GameFramework/PlayerInput.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace
{
constexpr auto CombatFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
constexpr float CombatFrame = 1.f / 60.f;

void StartCombat(FFlightRun& Run, EThunderFlightMode Mode)
{
	Run.Reset(291);
	Run.Armory.ConfigureSortie(EArmAffix::Precision);
	Run.Armory.Slots[1] = {EArmWeapon::Plasma, 1};
	Run.Armory.Slots[2] = {EArmWeapon::Seeker, 1};
	Run.LaunchSortie(Mode, 2);
	Run.bAutoMain = false;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightInputDefaultsTest, "ThunderFlight.Sortie.InputDefaults", CombatFlags)
bool FFlightInputDefaultsTest::RunTest(const FString& Parameters)
{
	// Exercise the project's configured PlayerInput subclass without binding any action delegates.
	UPlayerInput* Input = NewObject<UPlayerInput>(GetTransientPackage(), UInputSettings::GetDefaultPlayerInputClass());
	const FName Actions[] = {TEXT("SortieMain"), TEXT("SortieLeft"), TEXT("SortieRight"),
		TEXT("SortieSkill"), TEXT("SortieEvade"), TEXT("SortieAuto")};
	for (const FName ActionName : Actions)
	{
		const auto& Keys = Input->GetKeysForAction(ActionName);
		TestTrue(ActionName.ToString() + TEXT(" has a live key mapping at startup"),
			Keys.ContainsByPredicate([](const auto& Mapping) { return Mapping.Key.IsValid(); }));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightManualCombatTest, "ThunderFlight.Sortie.ManualWeaponsAndSkills", CombatFlags)
bool FFlightManualCombatTest::RunTest(const FString& Parameters)
{
	for (auto Mode : {EThunderFlightMode::Classic, EThunderFlightMode::FreeFlight})
	{
		FFlightRun Run;
		FFlightFreeMode Flight;
		StartCombat(Run, Mode);
		Flight.ResetSimulation(291);
		auto Step = [&]()
		{
			if (Mode == EThunderFlightMode::Classic) Run.Step(CombatFrame, FVector2D::ZeroVector, false);
			else Flight.Step(CombatFrame, {}, Run);
		};
		Step();
		TestTrue(TEXT("All unpressed groups hold fire"), Run.Shots.IsEmpty() && Flight.Shots.IsEmpty());
		Run.SetFireInput(false, false, true);
		Step();
		TestEqual(TEXT("A seeker cannot spend its cooldown without a contact"), Run.GunCooldown[2], 0.f);
		Run.SetFireInput(false, true, false);
		Run.Heat = 88;
		Step();
		TestTrue(TEXT("Manual side group launches and fills heat"), Run.bOverheated && Run.GunCooldown[1] > 0 &&
			(!Flight.Shots.IsEmpty() || !Run.Shots.IsEmpty()));
		Run.SetFireInput(true, false, false);
		Step();
		TestTrue(TEXT("Main gun remains available while side groups cool"), Run.GunCooldown[0] > 0 && Run.OverheatSeconds > 0);
		Run.SkillIndex = 2;
		Run.ActivateSkill();
		TestTrue(TEXT("Venting clears the heat lock and takes skill cooldown"), !Run.bOverheated && Run.Heat < 40 && Run.SkillCooldown > 0);
		const float VentHeat = Run.Heat;
		Run.ActivateSkill();
		TestEqual(TEXT("A cooldown cannot vent a second time"), Run.Heat, VentHeat);
		Run.Evade();
		const float Before = Run.HUD.HP;
		Run.TakeHit(20);
		TestTrue(TEXT("Base evasion survives a hit while the equipped skill is cooling"), Run.Invincible > 0 &&
			Run.EvadeCooldown > 0 && Run.HUD.HP == Before);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightCombatSaveTest, "ThunderFlight.Sortie.CombatCheckpoint", CombatFlags)
bool FFlightCombatSaveTest::RunTest(const FString& Parameters)
{
	FFlightRun Run;
	FFlightFreeMode Flight;
	StartCombat(Run, EThunderFlightMode::FreeFlight);
	Flight.ResetSimulation(291);
	Run.SetFireInput(false, true, false);
	Flight.Step(CombatFrame, {}, Run);
	Run.TurretHP[0] = 7;
	Run.SkillIndex = 1;
	Run.ActivateSkill();
	TArray<uint8> Data;
	FMemoryWriter Writer(Data);
	Run.SerializeCombat(Writer);
	Flight.SerializeSimulation(Writer);

	FFlightRun Loaded;
	FFlightFreeMode Free;
	StartCombat(Loaded, EThunderFlightMode::FreeFlight);
	Free.ResetSimulation(0);
	FMemoryReader Reader(Data);
	Loaded.SerializeCombat(Reader);
	Free.SerializeSimulation(Reader);
	TestTrue(TEXT("All bytes restore without issuing a second skill or held input"), !Reader.IsError() && Reader.AtEnd()
		&& Loaded.DecoyTime == Run.DecoyTime && Loaded.TurretHP[0] == 7 && !Loaded.bFireHeld[1]);
	TestTrue(TEXT("Spatial flight and projectile momentum survive a save"), Free.Position.Equals(Flight.Position)
		&& Free.Shots.Num() > 0 && Free.Shots.Num() == Flight.Shots.Num() && Free.Shots[0].Velocity.Equals(Flight.Shots[0].Velocity));
	TestTrue(TEXT("Slot heat and cooldown survive a save"), Loaded.Heat == Run.Heat && Loaded.GunCooldown[1] == Run.GunCooldown[1]);
	TestTrue(TEXT("Armour and exposed core return distinct damage and counters"), Loaded.ResolveArmor(10, EFlightFoe::Commander, 1, 1, 1)
		< Loaded.ResolveArmor(10, EFlightFoe::Commander, 1, 4, 1) && Loaded.ArmorHits == 1 && Loaded.WeakHits == 1);
	const float Guns[2] = {0, 38};
	TestEqual(TEXT("A destroyed gun skips its scheduled volley"), FlightCombat::FlagshipVolley(1.25f, CombatFrame, false, Guns), INDEX_NONE);
	TestEqual(TEXT("The other gun still fires on schedule"), FlightCombat::FlagshipVolley(2.45f, CombatFrame, false, Guns), 1);
	return true;
}
#endif
