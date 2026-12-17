// Aryntra OS - Task Control Block (TCB) & State Transition Implementation (MS-03.3)
#include "../include/execution/task.hpp"

namespace aryntra::execution {

const char* task_state_name(TaskState state) {
    switch (state) {
        case TaskState::Created:     return "Created";
        case TaskState::Active:      return "Active";
        case TaskState::Terminating: return "Terminating";
        case TaskState::Terminated:  return "Terminated";
        default:                     return "Unknown";
    }
}

bool validate_task_transition(TaskState current, TaskState target) {
    if (current == target) {
        return true; // No-op transition
    }

    switch (current) {
        case TaskState::Created:
            // Created task can activate or be cancelled immediately
            return (target == TaskState::Active || target == TaskState::Terminated);

        case TaskState::Active:
            // Active task can begin termination or terminate directly
            return (target == TaskState::Terminating || target == TaskState::Terminated);

        case TaskState::Terminating:
            // Terminating task can only reach Terminated
            return (target == TaskState::Terminated);

        case TaskState::Terminated:
            // Terminal state: no further transitions permitted
            return false;

        default:
            return false;
    }
}

} // namespace aryntra::execution
