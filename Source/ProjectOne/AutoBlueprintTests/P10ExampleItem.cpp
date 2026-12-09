#include "P10ExampleItem.h"

#include "Components/TreeView.h"

void UP10ExampleItem::SupplyTreeChildren(UTreeView* View)
{
	if (View)
	{
		View->SetOnGetItemChildren(this, &UP10ExampleItem::GetChildren);
	}
}

void UP10ExampleItem::GetChildren(UObject* Item, TArray<UObject*>& OutChildren)
{
	const UP10ExampleItem* Parent = Cast<UP10ExampleItem>(Item);

	if (Parent)
	{
		for (UP10ExampleItem* Child : Parent->Children)
		{
			OutChildren.Add(Child);
		}
	}
}
