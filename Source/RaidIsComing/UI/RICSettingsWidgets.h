#pragma once

#include "Blueprint/UserWidget.h"
#include "RICSettingsWidgets.generated.h"

UCLASS()
class URICSettingsWidget : public UUserWidget
{
    GENERATED_BODY()

protected:
    virtual void NativeConstruct() override;
};

UCLASS()
class URICGraphicsSettingsWidget : public UUserWidget
{
    GENERATED_BODY()

protected:
    virtual void NativeConstruct() override;
};
