/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The commands for MES, the part of the newer chips that gives out the queues.
 * Included after mes_v11_api_def.h or mes_v12_api_def.h, which differ a little.
 */


#define STATUS(command, type) \
	case command: \
		status = (const struct MES_API_STATUS*)((const char*)frame \
			+ offsetof(union type, api_status)); \
		break


static bool
read_mes(const void* frame, struct amd_mes_command* command)
{
	const union MES_API_HEADER* header = frame;
	const union MESAPI__ADD_QUEUE* add = frame;
	const struct MES_API_STATUS* status = NULL;

	memset(command, 0, sizeof(*command));
	command->number = header->opcode;
	switch (header->opcode) {
		STATUS(MES_SCH_API_SET_HW_RSRC, MESAPI_SET_HW_RESOURCES);
		STATUS(MES_SCH_API_SET_HW_RSRC_1, MESAPI_SET_HW_RESOURCES_1);
		STATUS(MES_SCH_API_SET_SCHEDULING_CONFIG, MESAPI__SET_SCHEDULING_CONFIG);
		STATUS(MES_SCH_API_ADD_QUEUE, MESAPI__ADD_QUEUE);
		STATUS(MES_SCH_API_REMOVE_QUEUE, MESAPI__REMOVE_QUEUE);
		STATUS(MES_SCH_API_SUSPEND, MESAPI__SUSPEND);
		STATUS(MES_SCH_API_RESUME, MESAPI__RESUME);
		STATUS(MES_SCH_API_RESET, MESAPI__RESET);
		STATUS(MES_SCH_API_QUERY_SCHEDULER_STATUS, MESAPI__QUERY_MES_STATUS);
		STATUS(MES_SCH_API_MISC, MESAPI__MISC);
		default:
			return false;
	}
	command->report = status->api_completion_fence_addr;
	command->value = status->api_completion_fence_value;
	if (header->opcode == MES_SCH_API_ADD_QUEUE) {
		command->adds = true;
		command->draws = add->queue_type == MES_QUEUE_TYPE_GFX;
		command->description = add->mqd_addr;
		command->doorbell = add->doorbell_offset;
		command->pipe = add->pipe_id;
		command->queue = add->queue_id;
	}
	return true;
}
