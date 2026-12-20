#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Searchlight.generated.h"

class ADayNightManager;
class APlayerController;
class ASearchlightZone;
class USceneComponent;
class UStaticMeshComponent;
class USpotLightComponent;
class UExponentialHeightFogComponent;
class UMaterialInterface;
class UProceduralMeshComponent;

UCLASS(Blueprintable)
class RAIDISCOMING_API ASearchlight : public AActor
{
    GENERATED_BODY()

public:
    ASearchlight();

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Searchlight")
    int32 ZoneNumber = 1;

    void SetPlayerControl(bool bSelected);
    FVector GetBeamOrigin() const;
    bool UsesCapitolCoverageRing() const { return bUseCapitolCoverageRing; }
    double GetGroundCoverageRadius(double GroundZ) const;
    virtual void Tick(float DeltaSeconds) override;
    virtual void OnConstruction(const FTransform& Transform) override;

    // Совместимость со старыми вызовами. Параметр больше не управляет светом:
    // прожектор автоматически работает ночью и выключается днем.
    UFUNCTION(BlueprintCallable, Category = "Searchlight")
    void SetActivationRequested(bool bRequested);

    UFUNCTION(BlueprintCallable, Category = "Searchlight")
    void SetAimLocation(FVector WorldLocation);

    UFUNCTION(BlueprintPure, Category = "Searchlight")
    bool IsLightActive() const;

    // Shape-компоненты (Box/Sphere/Capsule) проверяются по их форме.
    // Если есть компоненты с тегом SearchlightVolume, проверяются только они.
    // Без этого тега для мешей сохранена приблизительная проверка по bounds.
    // IgnoreSearchlight исключает компонент. Препятствия/тени не учитываются.
    UFUNCTION(BlueprintPure, Category = "Searchlight")
    bool IsActorIlluminated(const AActor* TargetActor) const;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Searchlight")
    TObjectPtr<USceneComponent> SceneRoot;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Searchlight")
    TObjectPtr<UStaticMeshComponent> TowerMesh;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Searchlight")
    TObjectPtr<USpotLightComponent> SpotLight;

    UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Searchlight")
    TObjectPtr<ADayNightManager> DayNightManager;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Searchlight|Settings", meta = (ClampMin = "0"))
    float LightIntensity = 100000.0f;

    // Половина внешнего угла конуса, в градусах.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Searchlight|Settings", meta = (ClampMin = "1", ClampMax = "80"))
    float ConeHalfAngle = 25.0f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Searchlight|Settings", meta = (ClampMin = "1", Units = "cm"))
    float MaxRange = 3000.0f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Searchlight|Settings", meta = (ClampMin = "1"))
    float RotationSpeed = 90.0f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Searchlight|Settings")
    FLinearColor LightColor = FLinearColor::White;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Searchlight|Aiming")
    bool bUseCapitolSearchlight = true;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Searchlight|Settings", meta = (ClampMin = "1", Units = "cm"))
    float CapitolBeamRange = 6500.0f;
    // Мышь задает только направление по кругу.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Searchlight|Aiming")
    bool bRotateOnlyHorizontally = true;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Searchlight|Aiming", meta = (ClampMin = "-89", ClampMax = "-1", Units = "deg"))
    float FixedPitch = -45.0f;

    // Высота плоскости наведения относительно позиции актора.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Searchlight|Aiming", meta = (Units = "cm"))
    float AimPlaneHeightOffset = 0.0f;

    // Отключить, если внешняя система передает цель через SetAimLocation.
    // Эта настройка влияет только на наведение, а не на включение света.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Searchlight|Input")
    bool bFollowMouseCursor = true;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    friend class ASearchlightZone;
    bool bPlayerControlled = true;
    bool bUseCapitolCoverageRing = false;
    bool bHadVolumetricFog = false;
    float CapitolMinPitch = -45.f;
    bool bHasAimLocation = false;
    FVector AimLocation = FVector::ZeroVector;
    TWeakObjectPtr<APlayerController> InputPlayerController;
    TWeakObjectPtr<ASearchlightZone> ZoneMarker;
    TWeakObjectPtr<UExponentialHeightFogComponent> CapitolFog;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> CapitolBeamMaterial;
    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> CapitolBeamVisual;

    void UpdateAimFromCursor();
    void UpdateBeamRotation(float DeltaSeconds);
    void RevealEnemiesInBeam();
    bool UsesDirectedSweep() const;
    void ConfigureDirectedSweep(double GroundZ);
    void CreateCapitolBeamVisual(double GroundZ);
    void FaceBeamToCamera();

    UFUNCTION()
    void HandleNightStateChanged(bool bNight);

    void ApplySettings();
    void PositionCapitolBeam(FVector& Base, float& BaseRadius);
    void RefreshActivation();
};
