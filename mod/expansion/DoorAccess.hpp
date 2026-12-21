#pragma once

#include "EstateSites.hpp"

namespace expansion {

bool openListingDoor(const EstateDoor& door);
void keepListingDoorWhileOccupied(uint64_t id, bool required);
bool listingDoorIsOpen(uint64_t id);
#ifdef DOORBREACH_LIVE_PROBES
void logSurveyDoors(vise::Vec3 at);
#endif

} // namespace expansion
