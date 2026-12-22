#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "RICAudioSettingsSubsystem.generated.h"

class USoundBase;

UCLASS()
class URICAudioSettingsSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    URICAudioSettingsSubsystem();
    void PreviewMusicVolume(float Value);

protected:
    virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;
    virtual void OnWorldBeginPlay(UWorld& World) override;

private:
    UPROPERTY()
    TObjectPtr<USoundBase> BackgroundMusic;
};
