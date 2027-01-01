#pragma once
// UI Automation. Its header defines its numbers anew in each C file that has it, which then don't link together: here are
// the ones in use.
#define __UIA_PatternIds_MODULE_DEFINED__
#define __UIA_EventIds_MODULE_DEFINED__
#define __UIA_PropertyIds_MODULE_DEFINED__
#define __UIA_TextAttributeIds_MODULE_DEFINED__
#define __UIA_ControlTypeIds_MODULE_DEFINED__
#define __UIA_AnnotationTypes_MODULE_DEFINED__
#define __UIA_StyleIds_MODULE_DEFINED__
#define __UIA_LandmarkTypeIds_MODULE_DEFINED__
#define __UIA_HeadingLevelIds_MODULE_DEFINED__
#define __UIA_ChangeIds_MODULE_DEFINED__
#define __UIA_MetadataIds_MODULE_DEFINED__
#define UIA_ScrollPatternNoScroll __attribute__((selectany)) bc_no_scroll
#include <uiautomation.h>

#define UIA_AutomationIdPropertyId 30011
#define UIA_ControlTypePropertyId 30003
#define UIA_ExpandCollapsePatternId 10005
#define UIA_InvokePatternId 10000
#define UIA_IsPasswordPropertyId 30019
#define UIA_IsTextPatternAvailablePropertyId 30040
#define UIA_MenuBarControlTypeId 50010
#define UIA_MenuItemControlTypeId 50011
#define UIA_TextPatternId 10014
#define UIA_TogglePatternId 10015
