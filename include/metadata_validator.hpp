#ifndef IITM_METADATA_VALIDATOR_HPP
#define IITM_METADATA_VALIDATOR_HPP

#include <filesystem>
#include <string>
#include <vector>

namespace iitm {

enum class Severity {
    info,
    warning,
    error
};

struct ValidationIssue {
    Severity severity;
    std::string code;
    std::string message;
};

struct ValidationResult {
    bool ok = true;
    std::vector<ValidationIssue> issues;

    void add(Severity severity, std::string code, std::string message);
    int error_count() const;
    int warning_count() const;
};

ValidationResult validate_metadata_directory(const std::filesystem::path &root);
const char *severity_name(Severity severity);

}  // namespace iitm

#endif

