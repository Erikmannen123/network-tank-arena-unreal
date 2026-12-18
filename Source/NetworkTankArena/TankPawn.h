#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "TankControlIntent.h"
#include "TankPawn.generated.h"

class UCapsuleComponent;
class USceneComponent;
class UStaticMeshComponent;
class USpringArmComponent;
class UCameraComponent;
class UTankMovementComponent;

UCLASS()
class NETWORKTANKARENA_API ATankPawn : public APawn
{
	GENERATED_BODY()

public:
	ATankPawn();
	virtual void Tick(float DeltaTime) override;
	virtual UPawnMovementComponent* GetMovementComponent() const override;
	virtual void NotifyControllerChanged() override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void Restart() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void SubmitControlIntent(const FTankControlIntent& Intent);
	void ClearControlIntent();
	double GetGameplayPlaneZ() const;
	float GetCanonicalTurretWorldYaw() const { return CanonicalTurretWorldYaw; }
	
	//Shooting
	UFUNCTION(Server, Reliable)
	void ServerFire();
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_Health)
	int32 Health = 100;
	UFUNCTION(BlueprintImplementableEvent, Category = "Tank|Health")
	void OnHealthChanged(int32 NewHealth);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	friend class FTankMultiplayerAuthorityTest;
	friend class FTankMultiplayerLifecycleTest;
	friend class FTankMultiplayerContentTest;

	UFUNCTION()
	void OnRep_CanonicalTurretWorldYaw(float OldTurretWorldYaw);

	void UpdateControllerTickPrerequisite();
	void ApplyPresentation(float DeltaTime);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tank|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCapsuleComponent> CollisionRoot;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tank|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> VisualRoot;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tank|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> ChassisVisualPivot;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tank|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> ChassisMesh;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tank|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> TurretYawPivot;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tank|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> TurretMesh;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tank|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> BarrelMesh;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tank|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USpringArmComponent> CameraBoom;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tank|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCameraComponent> FollowCamera;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tank|Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UTankMovementComponent> TankMovement;

	UPROPERTY(EditDefaultsOnly, Category = "Tank|Presentation", meta = (ClampMin = "0", Units = "cm"))
	float HoverAmplitude = 3.f;
	UPROPERTY(EditDefaultsOnly, Category = "Tank|Presentation", meta = (ClampMin = "0", Units = "Hz"))
	float HoverFrequencyHz = 1.f;
	UPROPERTY(EditDefaultsOnly, Category = "Tank|Presentation", meta = (ClampMin = "0", ClampMax = "15", Units = "deg"))
	float MaxBankDegrees = 4.f;
	UPROPERTY(EditDefaultsOnly, Category = "Tank|Presentation", meta = (ClampMin = "0"))
	float BankInterpSpeed = 8.f;

	FTankControlIntent CurrentIntent;
	// Independent gameplay state: cosmetic component transforms are never replicated.
	UPROPERTY(ReplicatedUsing = OnRep_CanonicalTurretWorldYaw)
	float CanonicalTurretWorldYaw = 0.f;
	// Intent is refreshed by producers, not replicated. Stop if unreliable updates cease.
	static constexpr float ControlIntentTimeoutSeconds = 0.5f;
	float ControlIntentAgeSeconds = 0.f;
	FTransform BaseVisualTransform = FTransform::Identity;
	FTransform BaseChassisTransform = FTransform::Identity;
	double HoverPhase = 0.0;
	float CurrentBankDegrees = 0.f;
	float PreviousPresentationYaw = 0.f;
	TWeakObjectPtr<AController> TickController;
	
	//Turret smooting
	float TurretSmoothYawOffset = 0.f;
	
	//Mesh smoothing
	virtual void PostNetReceiveLocationAndRotation() override;
	FVector SmoothOffset = FVector::ZeroVector;
	float SmoothYawOffset = 0.f;
	UPROPERTY(EditDefaultsOnly, Category = "Tank|Smoothing") float SmoothSpeed = 15.f;
	UPROPERTY(EditDefaultsOnly, Category = "Tank|Smoothing") float MaxSmoothDist = 300.f;
	
	//Shooting
	UPROPERTY(Replicated)
	float FireCooldown = 0.0;
	FTransform SpawnLocation = FTransform::Identity;
	
	UFUNCTION()
	void OnRep_Health();
};
