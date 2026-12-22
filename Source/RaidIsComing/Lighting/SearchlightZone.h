#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SearchlightZone.generated.h"

class ASearchlight;
class UStaticMeshComponent;
class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UTextRenderComponent;
class UMaterialInstanceDynamic;
class URICMoneyComponent;

UCLASS()
class RAIDISCOMING_API ASearchlightZone : public AActor
{
    GENERATED_BODY()
public:
    ASearchlightZone();
    virtual void OnConstruction(const FTransform& Transform) override;

    UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="Searchlight", meta=(ClampMin="2"))
    int32 Number = 2;

    UPROPERTY(EditAnywhere, Category="Searchlight", meta=(ClampMin="401", Units="cm"))
    float BeamRange = 3000.f;

    UPROPERTY(EditAnywhere, Category="Searchlight")
    TSubclassOf<ASearchlight> LightClass;

    // The price is printed on the Projector button artwork.
    static constexpr int32 ConstructionCost = 300;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Searchlight")
    TObjectPtr<ASearchlight> Light;

    float BaseRadius = 130.f;
    double FixedOutlineRadius = 0.0;
    void SetHighlight(bool bSelected, bool bPreview);
    void SetAimOutlineVisible(bool bVisible);
    bool CanBuild(const URICMoneyComponent& Money) const;
    bool Build(URICMoneyComponent& Money);

protected:
    virtual void BeginPlay() override;

private:
    bool bIsSelected = false;
    bool bShowAimOutline = false;

    UFUNCTION()
    void HandleNightStateChanged(bool bNight);
    UPROPERTY(Transient)
    TObjectPtr<class UMaterialInterface> SelectionMaterial;
    UPROPERTY()
    TObjectPtr<class UStaticMesh> DefaultTowerMesh;
    friend class ASearchlight;
    void InstallTowerModel(ASearchlight& Searchlight);
    void PrepareMaterials();
    void RebuildOutline();
    UPROPERTY(VisibleAnywhere, Category="Searchlight|Components")
    TObjectPtr<UStaticMeshComponent> Pad;
    UPROPERTY(VisibleAnywhere, Category="Searchlight|Components")
    TObjectPtr<UInstancedStaticMeshComponent> Ring; // Serialized by existing level instances.
    UPROPERTY(VisibleAnywhere, Category="Searchlight|Components")
    TObjectPtr<UProceduralMeshComponent> RangeRibbon;
    UPROPERTY(VisibleAnywhere, Category="Searchlight|Components")
    TObjectPtr<UTextRenderComponent> Label;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> PadMaterial;
};
