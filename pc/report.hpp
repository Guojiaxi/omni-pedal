// What the PC programs have in common.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "omni/config.hpp"
#include "omni/engine.hpp"
#include "omni/message.hpp"

namespace omni::pc {

// Placeholders: nothing has been measured on the Seed3, so passing the Fit
// check here says nothing about real speed.
inline constexpr omni::PlatformCosts kPlaceholderCosts = {
    {OMNI_PC_PLACEHOLDER_COST_DRIVE, OMNI_PC_PLACEHOLDER_COST_EQ, OMNI_PC_PLACEHOLDER_COST_DELAY},
    OMNI_PC_PLACEHOLDER_COST_OVERHEAD,
    OMNI_PC_PLACEHOLDER_COST_LIMIT};

// Reads at most `limit` bytes.
bool read_file(const std::string& path, std::size_t limit, std::string& out);

// Says on stderr why the Config in `text`, read from `path`, was refused. A
// fault in the text is given as file:line:column.
void print_rejection(const std::string& path, std::string_view text, const Rejection& rejection);

// Lists a Config's name, Effects and values on stdout.
void print_config(const Config& config);

// Why there is no active Config, as the end of a sentence.
std::string_view describe(NoConfig why);

}  // namespace omni::pc
