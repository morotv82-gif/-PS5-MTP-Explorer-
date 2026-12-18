#include "mtp_explorer/file_operations.hpp"

#include <cassert>
#include <string>
#include <vector>

using namespace mtp_explorer;

int main() {
    FileEntry source{"report.pdf", "", "mtp-123", EntryKind::File,
                     4096, true, true, false};
    FileCopyPlan plan;
    const std::vector<std::string> existing{
        "docs/report.pdf", "docs/report (1).pdf"
    };

    assert(plan_file_copy(source, true, "docs", existing,
                          CopyConflictPolicy::Rename, plan).ok());
    assert(plan.action == CopyPlanAction::Copy);
    assert(plan.destination_relative_path == "docs/report (2).pdf");
    assert(!plan.replace_existing);

    assert(plan_file_copy(source, true, "docs", existing,
                          CopyConflictPolicy::Skip, plan).ok());
    assert(plan.action == CopyPlanAction::Skip);
    assert(plan.destination_relative_path.empty());

    assert(plan_file_copy(source, true, "docs", existing,
                          CopyConflictPolicy::Replace, plan).ok());
    assert(plan.action == CopyPlanAction::Copy);
    assert(plan.destination_relative_path == "docs/report.pdf");
    assert(plan.replace_existing);

    assert(plan_file_copy(source, true, "", {}, CopyConflictPolicy::Rename,
                          plan).ok());
    assert(plan.destination_relative_path == "report.pdf");

    assert(!plan_file_copy(source, false, "docs", {}, CopyConflictPolicy::Skip,
                           plan).ok());

    FileEntry directory{"folder", "", "dir", EntryKind::Directory,
                        0, false, true, true};
    assert(!plan_file_copy(directory, true, "", {}, CopyConflictPolicy::Skip,
                           plan).ok());
    source.readable = false;
    assert(!plan_file_copy(source, true, "", {}, CopyConflictPolicy::Skip,
                           plan).ok());

    source.readable = true;
    source.size_known = false;
    assert(!plan_file_copy(source, true, "", {}, CopyConflictPolicy::Skip,
                           plan).ok());
    source.size_known = true;
    assert(!plan_file_copy(source, true, "", {}, static_cast<CopyConflictPolicy>(99),
                           plan).ok());
    source.name = "../escape.txt";
    assert(!plan_file_copy(source, true, "", {}, CopyConflictPolicy::Skip,
                           plan).ok());
    source.name = "bad\\name.txt";
    assert(!plan_file_copy(source, true, "", {}, CopyConflictPolicy::Skip,
                           plan).ok());
    source.name = "report.pdf";
    assert(!plan_file_copy(source, true, "../outside", {}, CopyConflictPolicy::Skip,
                           plan).ok());
    return 0;
}
