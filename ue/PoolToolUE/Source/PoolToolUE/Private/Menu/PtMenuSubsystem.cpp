// Owner: C7 (menus and settings). Stub by B1: no widgets yet.

#include "Menu/PtMenuSubsystem.h"

void UPtMenuSubsystem::ShowMainMenu()
{
	bOpen = true;
}

void UPtMenuSubsystem::ShowGameSetup()
{
	bOpen = true;
}

void UPtMenuSubsystem::ShowSettings()
{
	bOpen = true;
}

void UPtMenuSubsystem::ShowPauseMenu()
{
	bOpen = true;
}

void UPtMenuSubsystem::CloseMenus()
{
	bOpen = false;
}

bool UPtMenuSubsystem::IsMenuOpen() const
{
	return bOpen;
}
