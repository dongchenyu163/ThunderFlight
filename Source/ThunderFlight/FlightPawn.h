#pragma once

#include "GameFramework/Pawn.h"
#include "FlightRun.h"
#include "FlightFreeMode.h"
#include "FlightSnapshot.h"
#include "FlightPawn.generated.h"

class UCameraComponent;
class UProceduralMeshComponent;
class UMaterialInterface;
class USoundBase;

UCLASS()
class THUNDERFLIGHT_API AFlightPawn : public APawn
{
	GENERATED_BODY()
public:
	AFlightPawn();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UPROPERTY() TObjectPtr<UCameraComponent> FlightCamera;
	UPROPERTY() TObjectPtr<USceneComponent> Airframe;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Effects;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> Strips;
	UPROPERTY() TMap<int32, TObjectPtr<USceneComponent>> EnemyMounts;
	UPROPERTY() TObjectPtr<UMaterialInterface> FacetMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> AirframePaint;
	UPROPERTY() TArray<TObjectPtr<USoundBase>> Sounds;

	FFlightRun Run;
	FFlightFreeMode FreeFlight;
	FFlightArchive Archive;
	FFlightSnapshot Sortie;
	FHangarLoadout Draft;
	int32 EditRow = 0;
	bool bEditing = false, bAccounted = false, bNeedsSave = false, bCannotResume = false;
	float SinceSave = 0;
	FString Notice;
	int32 CoastSector = 0;
	float Accumulator = 0, Scroll = 0, DisplayTime = 0;
	void ResetToHangar();
	void Launch(EThunderFlightMode Mode, bool bLegacy = false);
	void SetFlightView(EThunderFlightMode Mode, int32 Seed);
	void ApplyFit(const FHangarLoadout& Fit, bool bAtLaunch);
	void OpenWorkshop();
	void WorkshopInput(APlayerController& PC);
	void RefreshHUD(bool bFitChanged = false);
	void ProcessAwards();
	bool Checkpoint();
	void ResumeSortie();
	void ReadMenuInput(APlayerController& PC);
	void RenderFormation();
	void PlayCues();
};
