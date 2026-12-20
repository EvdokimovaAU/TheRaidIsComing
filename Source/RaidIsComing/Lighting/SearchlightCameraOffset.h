#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraTypes.h"
#include "Camera/CameraModifier.h"
#include "SearchlightCameraOffset.generated.h"

// Apply a world-space pan after the usual camera rig has evaluated.
UCLASS()
class RAIDISCOMING_API USearchlightCameraOffset : public UCameraModifier
{
    GENERATED_BODY()
public:
    void CenterOn(FVector Target) { PendingTarget = Target; }
    void ClearOffset()
    {
        PendingTarget.Reset();
        Pan = FVector::ZeroVector;
    }
    virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& POV) override
    {
        if (PendingTarget.IsSet())
        {
            const FVector Target = PendingTarget.GetValue();
            const FVector Ray = POV.Rotation.Vector();
            FVector Center = POV.Location;
            if (Ray.Z < -KINDA_SMALL_NUMBER)
                Center += Ray * ((Target.Z - Center.Z) / Ray.Z);
            Pan = FVector(Target.X - Center.X, Target.Y - Center.Y, 0);
            PendingTarget.Reset();
        }
        POV.Location += Pan;
        return false;
    }
private:
    TOptional<FVector> PendingTarget;
    FVector Pan = FVector::ZeroVector;
};
