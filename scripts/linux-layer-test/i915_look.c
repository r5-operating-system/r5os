/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What only a file among i915's own can see. test-linux-i915.sh puts it there.
 */


#include <drm/drm_print.h>

#include "i915_drv.h"
#include "gt/intel_engine.h"
#include "gt/intel_gt.h"

int i915_keeps_screen(u64 start, u64 bytes);
void i915_show(void);


/*	i915 gives out places in the card's table. Whether that of the screen is taken,
	all of it and nothing else with it. */
int
i915_keeps_screen(u64 start, u64 bytes)
{
	struct pci_dev* pci = pci_get_domain_bus_and_slot(0, 0, PCI_DEVFN(2, 0));
	struct drm_i915_private* i915 = to_i915(pci_get_drvdata(pci));
	struct i915_ggtt* table = to_gt(i915)->ggtt;
	struct drm_mm_node* node;
	int found = 0;

	mutex_lock(&table->vm.mutex);
	drm_mm_for_each_node(node, &table->vm.mm) {
		if (node->start < start + bytes && start < node->start + node->size) {
			found += node->start == start && node->size == bytes
				&& node->color == I915_COLOR_UNEVICTABLE ? 1 : 100;
		}
	}
	mutex_unlock(&table->vm.mutex);
	pci_dev_put(pci);
	return found == 1;
}


/* what i915 itself says about its engines, for who looks why a test stands still */
void
i915_show(void)
{
	struct pci_dev* pci = pci_get_domain_bus_and_slot(0, 0, PCI_DEVFN(2, 0));
	struct drm_printer printer = drm_err_printer(NULL, "look");
	struct intel_engine_cs* engine;
	enum intel_engine_id id;

	if (pci == NULL)
		return;
	if (pci_get_drvdata(pci) != NULL) {
		for_each_engine(engine, to_gt(to_i915(pci_get_drvdata(pci))), id)
			intel_engine_dump(engine, &printer, "%s\n", engine->name);
	}
	pci_dev_put(pci);
}
