// The text that teaches the model to write instruments for this backend (B2, C3, C6, C7).
#pragma once
#include "octet/core/Model.h"
#include <string>
#include <vector>

namespace octet::csound {

/// A complete example instrument in the reference text. The part has notes, so the tests can check it.
struct Recipe {
    std::string description;
    Part part;
};

std::vector<Recipe> referenceRecipes();
std::string makeReferenceText();

} // namespace octet::csound
