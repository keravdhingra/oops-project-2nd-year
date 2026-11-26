/*
 * ERL-HUB: Post-Earthquake Multi-Agency Emergency Relief Logistics Hub
 * Course : Object-Oriented Programming Using C++ (CIC-211)
 * Standard: ISO C++11 or later (tested in C++11 and C++17 modes)
 *
 * This is an academic simulation. It is not connected to real emergency
 * agencies, vehicles, maps, GPS hardware, or medical supply systems.
 * All locations, capacities, priorities, fuel figures and missions are
 * synthetic demonstration data.
 */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ReliefOps {

namespace Logistics { class IncidentCommander; class DispatchCoordinator; }

namespace Core {

enum class CorridorKind { LAND, AIR, WATER };
enum class MissionStatus { PENDING, ALLOCATED, DISPATCHED, COMPLETED, CANCELLED };
enum class VehicleState { READY, DISPATCHED, MAINTENANCE };

inline const char* toString(CorridorKind value) {
    switch (value) {
        case CorridorKind::LAND: return "LAND";
        case CorridorKind::AIR: return "AIR";
        case CorridorKind::WATER: return "WATER";
    }
    return "UNKNOWN";
}

inline const char* toString(MissionStatus value) {
    switch (value) {
        case MissionStatus::PENDING: return "PENDING";
        case MissionStatus::ALLOCATED: return "ALLOCATED";
        case MissionStatus::DISPATCHED: return "DISPATCHED";
        case MissionStatus::COMPLETED: return "COMPLETED";
        case MissionStatus::CANCELLED: return "CANCELLED";
    }
    return "UNKNOWN";
}

inline bool finiteNumber(double value) {
    return value == value && value != std::numeric_limits<double>::infinity() &&
           value != -std::numeric_limits<double>::infinity();
}

inline void requireIdentifier(const std::string& value, const std::string& field) {
    if (value.empty() || value.size() > 64)
        throw std::invalid_argument(field + " must contain between 1 and 64 characters.");
}

struct Coordinate {
    double latitude;
    double longitude;

    Coordinate(double lat = 0.0, double lon = 0.0) : latitude(lat), longitude(lon) {
        if (!finiteNumber(lat) || !finiteNumber(lon) || lat < -90.0 || lat > 90.0 ||
            lon < -180.0 || lon > 180.0)
            throw std::invalid_argument("Coordinate is outside valid latitude/longitude bounds.");
    }
};

inline double haversineDistanceKm(const Coordinate& from, const Coordinate& to) {
    const double pi = 3.14159265358979323846;
    const double radiusKm = 6371.0088;
    const double radians = pi / 180.0;
    const double dLat = (to.latitude - from.latitude) * radians;
    const double dLon = (to.longitude - from.longitude) * radians;
    const double lat1 = from.latitude * radians;
    const double lat2 = to.latitude * radians;
    double a = std::sin(dLat / 2.0) * std::sin(dLat / 2.0) +
        std::cos(lat1) * std::cos(lat2) *
        std::sin(dLon / 2.0) * std::sin(dLon / 2.0);
    // Floating-point round-off can move a a tiny amount outside [0, 1].
    a = (std::max)(0.0, (std::min)(1.0, a));
    return radiusKm * 2.0 * std::atan2(std::sqrt(a), std::sqrt(1.0 - a));
}

inline double payloadUtilizationPercent(double payloadTonnes, double capacityTonnes) {
    if (capacityTonnes <= 0.0) return 0.0;
    return (payloadTonnes / capacityTonnes) * 100.0;
}

struct Corridor {
    std::string id;
    CorridorKind kind;
    double distanceKm;
    bool passable;
    unsigned riskIndex; // 0 = no reported risk, 100 = extreme reported risk.

    Corridor(const std::string& corridorId, CorridorKind corridorKind,
             double distance, bool isPassable, unsigned risk)
        : id(corridorId), kind(corridorKind), distanceKm(distance),
          passable(isPassable), riskIndex(risk) {
        requireIdentifier(id, "Corridor ID");
        if (!finiteNumber(distanceKm) || distanceKm <= 0.0)
            throw std::invalid_argument("Corridor distance must be finite and greater than zero.");
        if (riskIndex > 100U)
            throw std::invalid_argument("Corridor risk index must be in the range 0..100.");
    }
};

struct RouteAssessment {
    std::string corridorId;
    std::string mode;
    std::string description;
    double distanceKm;
    double requiredFuelLitres;
    unsigned riskIndex;

    RouteAssessment() : distanceKm(0.0), requiredFuelLitres(0.0), riskIndex(0U) {}
};

} // namespace Core

namespace Inventory {

class ReliefCargo {
private:
    std::string sku_;
    std::string description_;
    int units_;
    double unitWeightKg_;
    int priority_;

public:
    ReliefCargo() : units_(0), unitWeightKg_(0.0), priority_(1) {}

    ReliefCargo(const std::string& sku, const std::string& description,
                int units, double unitWeightKg, int priority = 1)
        : sku_(sku), description_(description), units_(units),
          unitWeightKg_(unitWeightKg), priority_(priority) {
        Core::requireIdentifier(sku_, "Cargo SKU");
        Core::requireIdentifier(description_, "Cargo description");
        if (units_ < 0) throw std::invalid_argument("Cargo units cannot be negative.");
        if (!Core::finiteNumber(unitWeightKg_) || unitWeightKg_ <= 0.0)
            throw std::invalid_argument("Cargo unit weight must be finite and greater than zero.");
        if (priority_ < 1 || priority_ > 10)
            throw std::invalid_argument("Cargo priority must be in the range 1..10.");
    }

    const std::string& sku() const { return sku_; }
    const std::string& description() const { return description_; }
    int units() const { return units_; }
    double unitWeightKg() const { return unitWeightKg_; }
    int priority() const { return priority_; }

    double totalWeightTonnes() const {
        return static_cast<double>(units_) * unitWeightKg_ / 1000.0;
    }

    void setUnits(int units) {
        if (units < 0) throw std::invalid_argument("Cargo units cannot be negative.");
        units_ = units;
    }

    // SKU is the stock identity; descriptions may be edited without changing identity.
    bool operator==(const ReliefCargo& other) const { return sku_ == other.sku_; }

    friend std::ostream& operator<<(std::ostream& out, const ReliefCargo& cargo) {
        return out << cargo.sku_ << ' ' << cargo.description_ << ' ' << cargo.units_
                   << ' ' << cargo.unitWeightKg_ << ' ' << cargo.priority_;
    }

    // Input schema: SKU DescriptionToken Units UnitWeightKg Priority.
    // Parsing is transactional: the target is assigned only after all fields validate.
    friend std::istream& operator>>(std::istream& in, ReliefCargo& cargo) {
        std::string sku, description;
        int units = 0, priority = 1;
        double unitWeight = 0.0;
        if (!(in >> sku >> description >> units >> unitWeight >> priority)) return in;
        try {
            ReliefCargo parsed(sku, description, units, unitWeight, priority);
            cargo = parsed;
        } catch (const std::exception&) {
            in.setstate(std::ios::failbit);
        }
        return in;
    }
};

class ReliefManifest {
private:
    ReliefCargo* items_;
    std::size_t size_;
    std::size_t capacity_;

    void reserve(std::size_t requested) {
        if (requested <= capacity_) return;
        if (requested > (std::numeric_limits<std::size_t>::max)() / sizeof(ReliefCargo))
            throw std::length_error("Manifest capacity overflow.");
        std::size_t next = capacity_ == 0 ? 2 : capacity_;
        while (next < requested) {
            if (next > (std::numeric_limits<std::size_t>::max)() / 2)
                throw std::length_error("Manifest capacity overflow.");
            next *= 2;
        }
        std::unique_ptr<ReliefCargo[]> replacement(new ReliefCargo[next]);
        for (std::size_t i = 0; i < size_; ++i) replacement[i] = items_[i];
        delete[] items_;
        items_ = replacement.release();
        capacity_ = next;
    }

public:
    // Parameterised dynamic constructor.
    explicit ReliefManifest(std::size_t initialCapacity = 2)
        : items_(initialCapacity ? new ReliefCargo[initialCapacity] : NULL),
          size_(0), capacity_(initialCapacity) {}

    // Deep copy constructor: the destination owns a distinct dynamic array.
    ReliefManifest(const ReliefManifest& other)
        : items_(other.capacity_ ? new ReliefCargo[other.capacity_] : NULL),
          size_(other.size_), capacity_(other.capacity_) {
        try {
            for (std::size_t i = 0; i < size_; ++i) items_[i] = other.items_[i];
        } catch (...) {
            delete[] items_;
            throw;
        }
    }

    // Move constructor transfers ownership without copying array elements.
    ReliefManifest(ReliefManifest&& other) noexcept
        : items_(other.items_), size_(other.size_), capacity_(other.capacity_) {
        other.items_ = NULL;
        other.size_ = 0;
        other.capacity_ = 0;
    }

    // Copy-and-swap provides the strong exception guarantee.
    ReliefManifest& operator=(const ReliefManifest& other) {
        if (this != &other) {
            ReliefManifest temporary(other);
            swap(temporary);
        }
        return *this;
    }

    ReliefManifest& operator=(ReliefManifest&& other) noexcept {
        if (this != &other) {
            delete[] items_;
            items_ = other.items_;
            size_ = other.size_;
            capacity_ = other.capacity_;
            other.items_ = NULL;
            other.size_ = 0;
            other.capacity_ = 0;
        }
        return *this;
    }

    ~ReliefManifest() { delete[] items_; }

    void swap(ReliefManifest& other) noexcept {
        std::swap(items_, other.items_);
        std::swap(size_, other.size_);
        std::swap(capacity_, other.capacity_);
    }

    void add(const ReliefCargo& cargo) {
        if (cargo.units() <= 0) throw std::invalid_argument("A manifest entry must contain positive units.");
        for (std::size_t i = 0; i < size_; ++i) {
            if (items_[i] == cargo) {
                if (std::fabs(items_[i].unitWeightKg() - cargo.unitWeightKg()) > 1e-9)
                    throw std::invalid_argument("A repeated SKU cannot use a different unit weight.");
                if (cargo.units() > (std::numeric_limits<int>::max)() - items_[i].units())
                    throw std::overflow_error("Manifest unit count overflow.");
                items_[i].setUnits(items_[i].units() + cargo.units());
                return;
            }
        }
        reserve(size_ + 1);
        items_[size_++] = cargo;
    }

    bool removeUnits(const ReliefCargo& cargo) {
        for (std::size_t i = 0; i < size_; ++i) {
            if (items_[i] == cargo) {
                if (cargo.units() <= 0 || items_[i].units() < cargo.units()) return false;
                items_[i].setUnits(items_[i].units() - cargo.units());
                if (items_[i].units() == 0) {
                    for (std::size_t j = i + 1; j < size_; ++j) items_[j - 1] = items_[j];
                    --size_;
                }
                return true;
            }
        }
        return false;
    }

    bool contains(const std::string& sku) const {
        for (std::size_t i = 0; i < size_; ++i) if (items_[i].sku() == sku) return true;
        return false;
    }

    std::size_t size() const { return size_; }
    bool empty() const { return size_ == 0; }

    double totalWeightTonnes() const {
        double sum = 0.0;
        for (std::size_t i = 0; i < size_; ++i) sum += items_[i].totalWeightTonnes();
        return sum;
    }

    const ReliefCargo& at(std::size_t index) const {
        if (index >= size_) throw std::out_of_range("Manifest index is out of range.");
        return items_[index];
    }

    ReliefCargo& at(std::size_t index) {
        if (index >= size_) throw std::out_of_range("Manifest index is out of range.");
        return items_[index];
    }

    ReliefManifest& operator+=(const ReliefCargo& cargo) { add(cargo); return *this; }

    ReliefManifest& operator-=(const ReliefCargo& cargo) {
        if (!removeUnits(cargo))
            throw std::underflow_error("Requested cargo is absent or the quantity is unavailable.");
        return *this;
    }

    friend std::ostream& operator<<(std::ostream& out, const ReliefManifest& manifest) {
        for (std::size_t i = 0; i < manifest.size_; ++i) out << manifest.items_[i] << '\n';
        return out;
    }
};

class DistributionDepot {
private:
    std::string depotName_;
    std::map<std::string, ReliefCargo> stock_;
    friend class DepotTransaction;
    friend class ReliefOps::Logistics::IncidentCommander;

public:
    explicit DistributionDepot(const std::string& name) : depotName_(name) {
        Core::requireIdentifier(depotName_, "Depot name");
    }

    const std::string& name() const { return depotName_; }

    DistributionDepot& operator+=(const ReliefCargo& cargo) {
        std::map<std::string, ReliefCargo>::iterator found = stock_.find(cargo.sku());
        if (found == stock_.end()) {
            stock_.insert(std::make_pair(cargo.sku(), cargo));
        } else {
            if (std::fabs(found->second.unitWeightKg() - cargo.unitWeightKg()) > 1e-9)
                throw std::invalid_argument("Depot SKU metadata mismatch: unit weight differs.");
            if (cargo.units() > (std::numeric_limits<int>::max)() - found->second.units())
                throw std::overflow_error("Depot stock quantity overflow.");
            found->second.setUnits(found->second.units() + cargo.units());
        }
        return *this;
    }

    DistributionDepot& operator-=(const ReliefCargo& cargo) {
        std::map<std::string, ReliefCargo>::iterator found = stock_.find(cargo.sku());
        if (cargo.units() <= 0 || found == stock_.end() || found->second.units() < cargo.units())
            throw std::underflow_error("Depot does not contain the requested cargo quantity.");
        found->second.setUnits(found->second.units() - cargo.units());
        return *this;
    }

    bool contains(const std::string& sku) const { return stock_.find(sku) != stock_.end(); }

    int unitsAvailable(const std::string& sku) const {
        std::map<std::string, ReliefCargo>::const_iterator found = stock_.find(sku);
        return found == stock_.end() ? 0 : found->second.units();
    }

    const ReliefCargo& require(const std::string& sku) const {
        std::map<std::string, ReliefCargo>::const_iterator found = stock_.find(sku);
        if (found == stock_.end()) throw std::out_of_range("Unknown cargo SKU: " + sku);
        return found->second;
    }

    ReliefCargo& require(const std::string& sku) {
        std::map<std::string, ReliefCargo>::iterator found = stock_.find(sku);
        if (found == stock_.end()) throw std::out_of_range("Unknown cargo SKU: " + sku);
        return found->second;
    }

    std::vector<ReliefCargo> snapshot() const {
        std::vector<ReliefCargo> result;
        result.reserve(stock_.size());
        for (std::map<std::string, ReliefCargo>::const_iterator it = stock_.begin();
             it != stock_.end(); ++it) result.push_back(it->second);
        return result;
    }
};

// RAII transaction: if commit() is not called, depot stock is restored.
class DepotTransaction {
private:
    DistributionDepot& depot_;
    std::map<std::string, ReliefCargo> before_;
    bool committed_;

    DepotTransaction(const DepotTransaction&);
    DepotTransaction& operator=(const DepotTransaction&);

public:
    explicit DepotTransaction(DistributionDepot& depot)
        : depot_(depot), before_(depot.stock_), committed_(false) {}

    void commit() noexcept { committed_ = true; }

    ~DepotTransaction() {
        if (!committed_) depot_.stock_.swap(before_);
    }
};

inline ReliefCargo& requireCargo(DistributionDepot& depot, const std::string& sku) {
    return depot.require(sku); // return-by-reference avoids an unnecessary cargo copy.
}

} // namespace Inventory

namespace Logistics {

class ReliefOpsException : public std::runtime_error {
public:
    explicit ReliefOpsException(const std::string& message) : std::runtime_error(message) {}
};
class CargoOverweightException : public ReliefOpsException {
public:
    CargoOverweightException() : ReliefOpsException("Cargo exceeds the vehicle's rated payload capacity.") {}
};
class FuelDepletionException : public ReliefOpsException {
public:
    FuelDepletionException() : ReliefOpsException("Available fuel is insufficient for the route and safety reserve.") {}
};
class DamagedCorridorException : public ReliefOpsException {
public:
    DamagedCorridorException() : ReliefOpsException("The requested corridor is reported blocked or damaged.") {}
};
class RouteCompatibilityException : public ReliefOpsException {
public:
    RouteCompatibilityException() : ReliefOpsException("Vehicle type is incompatible with the corridor type.") {}
};
class RouteSafetyException : public ReliefOpsException {
public:
    RouteSafetyException() : ReliefOpsException("The corridor risk index exceeds the vehicle's demonstration limit.") {}
};
class LifeSupportException : public ReliefOpsException {
public:
    LifeSupportException() : ReliefOpsException("Required emergency life-support equipment is not ready.") {}
};
class MissionStateException : public ReliefOpsException {
public:
    explicit MissionStateException(const std::string& message) : ReliefOpsException(message) {}
};
class AuditCorruptionException : public ReliefOpsException {
public:
    explicit AuditCorruptionException(const std::string& message) : ReliefOpsException(message) {}
};

class Mission {
private:
    std::string id_;
    std::string region_;
    int priority_;
    Core::MissionStatus status_;
    int allocatedUnits_;
    std::string assignedVehicle_;
    std::int64_t createdAt_;

    friend class IncidentCommander;
    friend class DispatchCoordinator;

public:
    Mission(const std::string& id, const std::string& region, int priority,
            std::int64_t createdAt = static_cast<std::int64_t>(std::time(NULL)))
        : id_(id), region_(region), priority_(priority),
          status_(Core::MissionStatus::PENDING), allocatedUnits_(0), createdAt_(createdAt) {
        Core::requireIdentifier(id_, "Mission ID");
        Core::requireIdentifier(region_, "Mission region");
        if (priority_ < 1 || priority_ > 10)
            throw std::invalid_argument("Mission priority must be in the range 1..10.");
    }

    const std::string& id() const { return id_; }
    const std::string& region() const { return region_; }
    int priority() const { return priority_; }
    Core::MissionStatus status() const { return status_; }
    int allocatedUnits() const { return allocatedUnits_; }
    const std::string& assignedVehicle() const { return assignedVehicle_; }
    std::int64_t createdAt() const { return createdAt_; }

    void updatePriority(int value) {
        if (value < 1 || value > 10) throw std::invalid_argument("Priority must be in the range 1..10.");
        if (status_ == Core::MissionStatus::DISPATCHED || status_ == Core::MissionStatus::COMPLETED)
            throw MissionStateException("Priority cannot be changed after dispatch.");
        priority_ = value;
    }

    void markAllocated(int units) {
        if (units <= 0) throw std::invalid_argument("Allocation quantity must be positive.");
        if (status_ != Core::MissionStatus::PENDING && status_ != Core::MissionStatus::ALLOCATED)
            throw MissionStateException("Only pending or allocated missions can receive stock.");
        if (units > (std::numeric_limits<int>::max)() - allocatedUnits_)
            throw std::overflow_error("Mission allocated-unit count overflow.");
        allocatedUnits_ += units;
        status_ = Core::MissionStatus::ALLOCATED;
    }

    void markCompleted() {
        if (status_ != Core::MissionStatus::DISPATCHED)
            throw MissionStateException("Only a dispatched mission can be completed.");
        status_ = Core::MissionStatus::COMPLETED;
    }

    void markCancelled() {
        if (status_ != Core::MissionStatus::PENDING && status_ != Core::MissionStatus::ALLOCATED)
            throw MissionStateException("Only a pending or allocated mission can be cancelled.");
        status_ = Core::MissionStatus::CANCELLED;
    }

    bool operator==(const Mission& other) const { return id_ == other.id_; }

    // The dispatch coordinator swaps a preallocated string to keep final commit non-throwing.
    void commitDispatch(std::string& preparedVehicleId, int additionalUnits) noexcept {
        assignedVehicle_.swap(preparedVehicleId);
        allocatedUnits_ += additionalUnits;
        status_ = Core::MissionStatus::DISPATCHED;
    }
};

// Unit I: inline calculations and reference-based state update.
inline double calculateDistanceKm(const Core::Coordinate& a, const Core::Coordinate& b) {
    return Core::haversineDistanceKm(a, b);
}
inline double calculatePayloadUtilization(double payload, double capacity) {
    return Core::payloadUtilizationPercent(payload, capacity);
}
inline Mission& updateMissionPriority(Mission& mission, int newPriority) {
    mission.updatePriority(newPriority);
    return mission; // return by reference permits a chained update without copying.
}

class IncidentCommander {
public:
    bool overrideTriage(Inventory::DistributionDepot& depot, const std::string& sku,
                        int units, Mission& mission, int triagePriority) const {
        if (units <= 0 || triagePriority < 9 || triagePriority > 10) return false;
        if (mission.status_ != Core::MissionStatus::PENDING &&
            mission.status_ != Core::MissionStatus::ALLOCATED) return false;
        std::map<std::string, Inventory::ReliefCargo>::iterator found = depot.stock_.find(sku);
        if (found == depot.stock_.end() || found->second.units() < units) return false;

        // Narrow friend access: only this audited emergency path can inspect private stock.
        Inventory::DepotTransaction transaction(depot);
        found = depot.stock_.find(sku); // re-find after transaction snapshot.
        found->second.setUnits(found->second.units() - units);
        mission.markAllocated(units);
        mission.updatePriority(triagePriority);
        transaction.commit();
        return true;
    }
};

// Overload A: standard quantity-based stock allocation.
inline bool allocateSupply(Inventory::DistributionDepot& depot, const std::string& sku,
                           int units, Mission& mission) {
    if (units <= 0 || (mission.status() != Core::MissionStatus::PENDING &&
        mission.status() != Core::MissionStatus::ALLOCATED)) return false;
    if (depot.unitsAvailable(sku) < units) return false;
    Inventory::DepotTransaction transaction(depot);
    try {
        const Inventory::ReliefCargo& stock = depot.require(sku);
        Inventory::ReliefCargo requested(stock.sku(), stock.description(), units,
                                         stock.unitWeightKg(), mission.priority());
        depot -= requested;
        mission.markAllocated(units);
        transaction.commit();
        return true;
    } catch (...) {
        throw;
    }
}

// Overload B: priority medical triage. The friend class performs the guarded override.
inline bool allocateSupply(Inventory::DistributionDepot& depot, const std::string& sku,
                           int units, Mission& mission, int triagePriority) {
    if (triagePriority < 9 || triagePriority > 10) return false;
    IncidentCommander commander;
    return commander.overrideTriage(depot, sku, units, mission, triagePriority);
}

class GPSBeacon {
private:
    Core::Coordinate coordinate_;
public:
    explicit GPSBeacon(const Core::Coordinate& coordinate = Core::Coordinate())
        : coordinate_(coordinate) {}
    const Core::Coordinate& coordinate() const { return coordinate_; }
    double distanceTo(const GPSBeacon& other) const {
        return calculateDistanceKm(coordinate_, other.coordinate_);
    }
};

class EmergencyLifeSupportUnit {
private:
    bool operational_;
    unsigned medicalPackCount_;
public:
    EmergencyLifeSupportUnit(bool operational = true, unsigned packs = 0)
        : operational_(operational), medicalPackCount_(packs) {}
    bool isReady() const { return operational_ && medicalPackCount_ > 0U; }
    unsigned packsAvailable() const { return medicalPackCount_; }
};

class TransportVehicle {
private:
    std::string vehicleId_;
    double payloadCapacityTonnes_;
    double fuelLitres_;
    Inventory::ReliefManifest manifest_;
    Core::VehicleState state_;
    static unsigned activeVehicles_;
    static double totalDispatchedTonnes_;
    static unsigned long successfulDispatches_;
    friend class DispatchCoordinator;

protected:
    TransportVehicle(const std::string& id, double capacityTonnes, double fuelLitres)
        : vehicleId_(id), payloadCapacityTonnes_(capacityTonnes), fuelLitres_(fuelLitres),
          manifest_(2), state_(Core::VehicleState::READY) {
        Core::requireIdentifier(vehicleId_, "Vehicle ID");
        if (!Core::finiteNumber(capacityTonnes) || capacityTonnes <= 0.0 ||
            !Core::finiteNumber(fuelLitres) || fuelLitres < 0.0)
            throw std::invalid_argument("Vehicle capacity and fuel must be valid finite values.");
        ++activeVehicles_;
    }

    Core::RouteAssessment estimateRoute(const Core::Corridor& corridor,
                                        const std::string& mode,
                                        double litresPerKm,
                                        double reserveLitres,
                                        unsigned maximumRisk) const {
        if (!corridor.passable) throw DamagedCorridorException();
        if (corridor.riskIndex > maximumRisk) throw RouteSafetyException();
        const double required = corridor.distanceKm * litresPerKm + reserveLitres;
        if (fuelLitres_ + 1e-9 < required) throw FuelDepletionException();
        Core::RouteAssessment result;
        result.corridorId = corridor.id;
        result.mode = mode;
        result.description = mode + " ROUTE " + corridor.id + " CLEARED";
        result.distanceKm = corridor.distanceKm;
        result.requiredFuelLitres = required;
        result.riskIndex = corridor.riskIndex;
        return result;
    }

    void commitDispatch(Inventory::ReliefManifest& preparedManifest,
                        const Core::RouteAssessment& assessment) noexcept {
        manifest_.swap(preparedManifest);
        fuelLitres_ -= assessment.requiredFuelLitres;
        state_ = Core::VehicleState::DISPATCHED;
        totalDispatchedTonnes_ += manifest_.totalWeightTonnes();
        ++successfulDispatches_;
    }

public:
    TransportVehicle(const TransportVehicle&) = delete;
    TransportVehicle& operator=(const TransportVehicle&) = delete;
    virtual ~TransportVehicle() { --activeVehicles_; }

    const std::string& vehicleId() const { return vehicleId_; }
    double payloadCapacityTonnes() const { return payloadCapacityTonnes_; }
    double payloadTonnes() const { return manifest_.totalWeightTonnes(); }
    double fuelRemainingLitres() const { return fuelLitres_; }
    Core::VehicleState state() const { return state_; }
    double payloadUtilization() const {
        return calculatePayloadUtilization(payloadTonnes(), payloadCapacityTonnes_);
    }
    const Inventory::ReliefManifest& manifest() const { return manifest_; }

    void loadCargo(const Inventory::ReliefCargo& cargo) {
        Inventory::ReliefManifest candidate(manifest_);
        candidate += cargo;
        if (candidate.totalWeightTonnes() > payloadCapacityTonnes_ + 1e-9)
            throw CargoOverweightException();
        manifest_.swap(candidate);
    }

    Inventory::ReliefManifest prepareManifest(const Inventory::ReliefCargo& cargo) const {
        Inventory::ReliefManifest candidate(manifest_);
        candidate += cargo;
        if (candidate.totalWeightTonnes() > payloadCapacityTonnes_ + 1e-9)
            throw CargoOverweightException();
        return candidate;
    }

    static unsigned activeVehicleCount() { return activeVehicles_; }
    static double totalDispatchedTonnes() { return totalDispatchedTonnes_; }
    static unsigned long successfulDispatchCount() { return successfulDispatches_; }
};

unsigned TransportVehicle::activeVehicles_ = 0U;
double TransportVehicle::totalDispatchedTonnes_ = 0.0;
unsigned long TransportVehicle::successfulDispatches_ = 0UL;

// Abstract base. Virtual inheritance in the branches creates one shared base
// subobject in HybridMobileMedicalUnit (diamond problem resolution).
class ReliefVehicle : public TransportVehicle {
protected:
    ReliefVehicle(const std::string& id, double capacityTonnes, double fuelLitres)
        : TransportVehicle(id, capacityTonnes, fuelLitres) {}
public:
    virtual ~ReliefVehicle() {}
    virtual Core::RouteAssessment evaluateRoute(const Core::Corridor& corridor) const = 0;
};

class GroundConvoy : public virtual ReliefVehicle {
private:
    GPSBeacon gps_;
    EmergencyLifeSupportUnit lifeSupport_;
public:
    GroundConvoy(const std::string& id, double capacityTonnes, double fuelLitres)
        : ReliefVehicle(id, capacityTonnes, fuelLitres),
          gps_(Core::Coordinate(28.6139, 77.2090)), lifeSupport_(true, 2U) {}

    Core::RouteAssessment evaluateRoute(const Core::Corridor& corridor) const override {
        if (corridor.kind != Core::CorridorKind::LAND) throw RouteCompatibilityException();
        if (!lifeSupport_.isReady()) throw LifeSupportException();
        return estimateRoute(corridor, "GROUND", 0.32, 10.0, 70U);
    }
};

class AerialTransport : public virtual ReliefVehicle {
protected:
    GPSBeacon gps_;
    EmergencyLifeSupportUnit lifeSupport_;
public:
    AerialTransport(const std::string& id, double capacityTonnes, double fuelLitres)
        : ReliefVehicle(id, capacityTonnes, fuelLitres),
          gps_(Core::Coordinate(28.6139, 77.2090)), lifeSupport_(true, 4U) {}

    Core::RouteAssessment evaluateRoute(const Core::Corridor& corridor) const override {
        if (corridor.kind != Core::CorridorKind::AIR) throw RouteCompatibilityException();
        if (!lifeSupport_.isReady()) throw LifeSupportException();
        return estimateRoute(corridor, "AIR", 1.75, 20.0, 55U);
    }
};

class AmphibiousCraft : public virtual ReliefVehicle {
protected:
    GPSBeacon gps_;
    EmergencyLifeSupportUnit lifeSupport_;
public:
    AmphibiousCraft(const std::string& id, double capacityTonnes, double fuelLitres)
        : ReliefVehicle(id, capacityTonnes, fuelLitres),
          gps_(Core::Coordinate(28.6139, 77.2090)), lifeSupport_(true, 3U) {}

    Core::RouteAssessment evaluateRoute(const Core::Corridor& corridor) const override {
        if (corridor.kind != Core::CorridorKind::WATER) throw RouteCompatibilityException();
        if (!lifeSupport_.isReady()) throw LifeSupportException();
        return estimateRoute(corridor, "WATER", 0.68, 8.0, 65U);
    }
};

// Diamond leaf: AerialTransport and AmphibiousCraft virtually inherit ReliefVehicle.
class HybridMobileMedicalUnit : public AerialTransport, public AmphibiousCraft {
public:
    HybridMobileMedicalUnit(const std::string& id, double capacityTonnes, double fuelLitres)
        : ReliefVehicle(id, capacityTonnes, fuelLitres),
          AerialTransport(id, capacityTonnes, fuelLitres),
          AmphibiousCraft(id, capacityTonnes, fuelLitres) {}

    Core::RouteAssessment evaluateRoute(const Core::Corridor& corridor) const override {
        if (corridor.kind == Core::CorridorKind::AIR)
            return AerialTransport::evaluateRoute(corridor);
        if (corridor.kind == Core::CorridorKind::WATER)
            return AmphibiousCraft::evaluateRoute(corridor);
        throw RouteCompatibilityException();
    }
};

struct UrgentMedicalFirst {
    bool operator()(const Mission& lhs, const Mission& rhs) const {
        if (lhs.priority() != rhs.priority()) return lhs.priority() > rhs.priority();
        if (lhs.createdAt() != rhs.createdAt()) return lhs.createdAt() < rhs.createdAt();
        return lhs.id() < rhs.id();
    }
};

struct DispatchQueueCompare {
    bool operator()(const Mission& lhs, const Mission& rhs) const {
        if (lhs.priority() != rhs.priority()) return lhs.priority() < rhs.priority();
        if (lhs.createdAt() != rhs.createdAt()) return lhs.createdAt() > rhs.createdAt();
        return lhs.id() > rhs.id();
    }
};

template <typename T, typename Compare>
class PriorityDispatchQueue {
private:
    std::priority_queue<T, std::vector<T>, Compare> queue_;
public:
    void push(const T& item) { queue_.push(item); }
    bool empty() const { return queue_.empty(); }
    std::size_t size() const { return queue_.size(); }
    const T& top() const {
        if (queue_.empty()) throw std::out_of_range("Priority dispatch queue is empty.");
        return queue_.top();
    }
    T pop() {
        if (queue_.empty()) throw std::out_of_range("Priority dispatch queue is empty.");
        T result = queue_.top();
        queue_.pop();
        return result;
    }
    bool tryPop(T& result) {
        if (queue_.empty()) return false;
        result = queue_.top();
        queue_.pop();
        return true;
    }
};

struct ColumnWidth { int value; };
inline ColumnWidth column(int width) { ColumnWidth result = { width }; return result; }
inline std::ostream& operator<<(std::ostream& out, ColumnWidth width) {
    out << std::left << std::setw(width.value);
    return out;
}

inline void printInventoryTable(std::ostream& out,
                                const std::vector<Inventory::ReliefCargo>& stock) {
    out << column(16) << "SKU" << column(24) << "DESCRIPTION"
        << column(10) << "UNITS" << column(13) << "WEIGHT(t)" << '\n';
    out << std::string(63, '-') << '\n';
    for (std::vector<Inventory::ReliefCargo>::const_iterator it = stock.begin();
         it != stock.end(); ++it) {
        out << column(16) << it->sku() << column(24) << it->description()
            << column(10) << it->units() << column(13) << std::fixed
            << std::setprecision(4) << it->totalWeightTonnes() << '\n';
    }
}

struct AuditRecord {
    std::uint64_t sequence;
    std::string missionId;
    std::string vehicleId;
    std::string action;
    std::uint64_t payloadGrams;
    std::int64_t timestamp;

    AuditRecord() : sequence(0), payloadGrams(0), timestamp(0) {}
};

class BinaryAuditStore {
private:
    static const std::uint32_t FORMAT_VERSION = 2U;
    static const std::uint32_t MAX_RECORDS = 100000U;
    static const std::uint32_t MAX_STRING_LENGTH = 1024U;

    static void writeU32(std::ostream& out, std::uint32_t value) {
        unsigned char bytes[4];
        for (unsigned i = 0; i < 4; ++i) bytes[i] = static_cast<unsigned char>((value >> (8U * i)) & 0xFFU);
        out.write(reinterpret_cast<const char*>(bytes), 4);
    }

    static void writeU64(std::ostream& out, std::uint64_t value) {
        unsigned char bytes[8];
        for (unsigned i = 0; i < 8; ++i) bytes[i] = static_cast<unsigned char>((value >> (8U * i)) & 0xFFU);
        out.write(reinterpret_cast<const char*>(bytes), 8);
    }

    static bool readU32(std::istream& in, std::uint32_t& value,
                        std::vector<unsigned char>* capture = NULL) {
        unsigned char bytes[4];
        in.read(reinterpret_cast<char*>(bytes), 4);
        if (!in) return false;
        value = 0;
        for (unsigned i = 0; i < 4; ++i) {
            value |= static_cast<std::uint32_t>(bytes[i]) << (8U * i);
            if (capture) capture->push_back(bytes[i]);
        }
        return true;
    }

    static bool readU64(std::istream& in, std::uint64_t& value,
                        std::vector<unsigned char>* capture = NULL) {
        unsigned char bytes[8];
        in.read(reinterpret_cast<char*>(bytes), 8);
        if (!in) return false;
        value = 0;
        for (unsigned i = 0; i < 8; ++i) {
            value |= static_cast<std::uint64_t>(bytes[i]) << (8U * i);
            if (capture) capture->push_back(bytes[i]);
        }
        return true;
    }

    static void writeString(std::ostream& out, const std::string& value) {
        if (value.size() > MAX_STRING_LENGTH)
            throw std::length_error("Audit string exceeds the format limit.");
        writeU32(out, static_cast<std::uint32_t>(value.size()));
        out.write(value.data(), static_cast<std::streamsize>(value.size()));
    }

    static bool readString(std::istream& in, std::string& value,
                           std::vector<unsigned char>& capture) {
        std::uint32_t length = 0;
        if (!readU32(in, length, &capture) || length > MAX_STRING_LENGTH) return false;
        std::vector<char> buffer(length);
        if (length) in.read(&buffer[0], static_cast<std::streamsize>(length));
        if (!in) return false;
        capture.insert(capture.end(), buffer.begin(), buffer.end());
        value.assign(buffer.begin(), buffer.end());
        return true;
    }

    static std::uint32_t checksum(const std::vector<unsigned char>& data) {
        // FNV-1a 32-bit: an integrity check, not a cryptographic signature.
        std::uint32_t hash = 2166136261U;
        for (std::vector<unsigned char>::const_iterator it = data.begin(); it != data.end(); ++it) {
            hash ^= static_cast<std::uint32_t>(*it);
            hash *= 16777619U;
        }
        return hash;
    }

    static void writeRecord(std::ostream& out, const AuditRecord& record) {
        std::ostringstream payload(std::ios::out | std::ios::binary);
        writeU64(payload, record.sequence);
        writeU64(payload, static_cast<std::uint64_t>(record.timestamp));
        writeU64(payload, record.payloadGrams);
        writeString(payload, record.missionId);
        writeString(payload, record.vehicleId);
        writeString(payload, record.action);
        const std::string bytes = payload.str();
        std::vector<unsigned char> data(bytes.begin(), bytes.end());
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        writeU32(out, checksum(data));
    }

public:
    static std::vector<AuditRecord> load(const std::string& path) {
        std::ifstream in(path.c_str(), std::ios::in | std::ios::binary);
        if (!in) throw AuditCorruptionException("Audit file could not be opened: " + path);
        char magic[4] = { 0, 0, 0, 0 };
        in.read(magic, 4);
        std::uint32_t version = 0, count = 0;
        if (!in || std::string(magic, 4) != "ERLH" || !readU32(in, version) ||
            !readU32(in, count) || version != FORMAT_VERSION || count > MAX_RECORDS)
            throw AuditCorruptionException("Audit header is invalid or unsupported.");

        std::vector<AuditRecord> records;
        records.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            AuditRecord record;
            std::vector<unsigned char> captured;
            std::uint64_t timestamp = 0;
            if (!readU64(in, record.sequence, &captured) ||
                !readU64(in, timestamp, &captured) ||
                !readU64(in, record.payloadGrams, &captured) ||
                !readString(in, record.missionId, captured) ||
                !readString(in, record.vehicleId, captured) ||
                !readString(in, record.action, captured))
                throw AuditCorruptionException("Audit record is truncated or contains an invalid length.");
            std::uint32_t storedChecksum = 0;
            if (!readU32(in, storedChecksum) || storedChecksum != checksum(captured))
                throw AuditCorruptionException("Audit record checksum mismatch.");
            record.timestamp = static_cast<std::int64_t>(timestamp);
            if (record.sequence != static_cast<std::uint64_t>(i + 1) || record.missionId.empty() ||
                record.vehicleId.empty() || record.action.empty())
                throw AuditCorruptionException("Audit record sequence or required field is invalid.");
            records.push_back(record);
        }
        char trailing = 0;
        if (in.read(&trailing, 1))
            throw AuditCorruptionException("Audit file contains unexpected trailing bytes.");
        if (!in.eof()) throw AuditCorruptionException("Audit file read failed unexpectedly.");
        return records;
    }

    static void saveAtomically(const std::string& path,
                               const std::vector<AuditRecord>& records) {
        if (records.size() > MAX_RECORDS) throw std::length_error("Audit record limit exceeded.");
        const std::string temporaryPath = path + ".tmp";
        {
            std::fstream file(temporaryPath.c_str(),
                              std::ios::in | std::ios::out | std::ios::binary | std::ios::trunc);
            if (!file) throw std::runtime_error("Could not create temporary audit file.");
            file.write("ERLH", 4);
            writeU32(file, FORMAT_VERSION);
            writeU32(file, 0U); // reserved record count, patched with seekp after serialization.
            for (std::vector<AuditRecord>::const_iterator it = records.begin();
                 it != records.end(); ++it) writeRecord(file, *it);
            file.seekp(8, std::ios::beg);
            writeU32(file, static_cast<std::uint32_t>(records.size()));
            file.flush();
            if (!file) throw std::runtime_error("Temporary audit write or seekp operation failed.");

            // seekg verifies that the patched header can be read back from the same stream.
            file.seekg(0, std::ios::beg);
            char magic[4] = { 0, 0, 0, 0 };
            std::uint32_t version = 0, count = 0;
            file.read(magic, 4);
            if (!file || std::string(magic, 4) != "ERLH" || !readU32(file, version) ||
                !readU32(file, count) || version != FORMAT_VERSION || count != records.size())
                throw std::runtime_error("Audit header read-back verification failed.");
            file.close();
            if (file.fail()) throw std::runtime_error("Temporary audit file close failed.");
        }

        // Full read-back includes record-length and checksum validation before commit.
        const std::vector<AuditRecord> verified = load(temporaryPath);
        if (verified.size() != records.size())
            throw std::runtime_error("Audit read-back record count mismatch; original file retained.");
        if (std::rename(temporaryPath.c_str(), path.c_str()) != 0) {
            std::remove(temporaryPath.c_str());
            throw std::runtime_error("Atomic rename failed; original audit file was retained.");
        }
    }

    static AuditRecord appendAtomically(const std::string& path, AuditRecord record) {
        std::vector<AuditRecord> records;
        std::ifstream probe(path.c_str(), std::ios::in | std::ios::binary);
        const bool exists = probe.good();
        probe.close();
        if (exists) records = load(path);
        if (records.size() >= MAX_RECORDS) throw std::length_error("Audit record limit reached.");
        record.sequence = static_cast<std::uint64_t>(records.size() + 1);
        records.push_back(record);
        saveAtomically(path, records);
        return record;
    }
};

class DispatchCoordinator {
public:
    // Prepare first, then stage stock deduction, persist the audit, and perform
    // only non-throwing in-memory commits. A failed audit automatically rolls
    // the depot back through DepotTransaction's destructor.
    static Core::RouteAssessment dispatch(Inventory::DistributionDepot& depot,
                                           const std::string& sku,
                                           int units,
                                           Mission& mission,
                                           ReliefVehicle& vehicle,
                                           const Core::Corridor& corridor,
                                           const std::string& auditPath) {
        if (units <= 0) throw std::invalid_argument("Dispatch units must be positive.");
        if (vehicle.state() != Core::VehicleState::READY)
            throw MissionStateException("Vehicle is not in the READY state.");
        if (mission.status() != Core::MissionStatus::PENDING &&
            mission.status() != Core::MissionStatus::ALLOCATED)
            throw MissionStateException("Mission is not in a dispatchable state.");
        if (depot.unitsAvailable(sku) < units)
            throw std::underflow_error("Dispatch rejected: depot stock is insufficient.");

        const Inventory::ReliefCargo& stock = depot.require(sku);
        Inventory::ReliefCargo shipment(stock.sku(), stock.description(), units,
                                        stock.unitWeightKg(), stock.priority());
        Inventory::ReliefManifest preparedManifest = vehicle.prepareManifest(shipment);
        Core::RouteAssessment assessment = vehicle.evaluateRoute(corridor);
        std::string preparedVehicleId = vehicle.vehicleId(); // allocate before commit.

        AuditRecord audit;
        audit.missionId = mission.id();
        audit.vehicleId = vehicle.vehicleId();
        audit.action = "DISPATCH_COMMITTED";
        audit.payloadGrams = static_cast<std::uint64_t>(
            std::floor(preparedManifest.totalWeightTonnes() * 1000000.0 + 0.5));
        audit.timestamp = static_cast<std::int64_t>(std::time(NULL));

        Inventory::DepotTransaction transaction(depot);
        depot -= shipment;
        BinaryAuditStore::appendAtomically(auditPath, audit); // may throw; depot then rolls back.
        vehicle.commitDispatch(preparedManifest, assessment);
        mission.commitDispatch(preparedVehicleId, units);
        transaction.commit();
        return assessment;
    }
};

} // namespace Logistics
} // namespace ReliefOps

namespace {

int testsRun = 0;
int testsPassed = 0;

void check(bool condition, const std::string& label) {
    ++testsRun;
    if (condition) {
        ++testsPassed;
        std::cout << "[PASS] " << label << '\n';
    } else {
        std::cout << "[FAIL] " << label << '\n';
    }
}

template <typename ExceptionType, typename Function>
bool throwsAs(Function action) {
    try { action(); }
    catch (const ExceptionType&) { return true; }
    catch (...) { return false; }
    return false;
}

int runSelfTests() {
    using namespace ReliefOps;
    using namespace ReliefOps::Core;
    using namespace ReliefOps::Inventory;
    using namespace ReliefOps::Logistics;
    std::cout << "ERL-HUB ADVANCED SELF-TESTS\n" << std::string(64, '=') << '\n';

    check(throwsAs<std::invalid_argument>([] { Coordinate invalid(92.0, 0.0); (void)invalid; }),
          "Coordinate latitude validation");

    ReliefManifest original(1);
    original += ReliefCargo("WATER", "DrinkingWater", 10, 20.0, 7);
    ReliefManifest copy(original);
    copy += ReliefCargo("BLANKET", "ThermalBlanket", 4, 1.2, 4);
    check(original.size() == 1 && copy.size() == 2, "Manifest deep-copy independence");
    ReliefManifest assigned;
    assigned = copy;
    assigned = assigned;
    check(assigned.size() == 2, "Manifest copy assignment and self-assignment safety");
    ReliefManifest moved(std::move(assigned));
    check(moved.size() == 2 && assigned.empty(), "Manifest move ownership transfer");

    DistributionDepot rollbackDepot("Rollback Depot");
    rollbackDepot += ReliefCargo("KIT", "TraumaKit", 10, 2.0, 10);
    {
        DepotTransaction tx(rollbackDepot);
        rollbackDepot -= ReliefCargo("KIT", "TraumaKit", 5, 2.0, 10);
    }
    check(rollbackDepot.unitsAvailable("KIT") == 10, "RAII inventory rollback when transaction is uncommitted");

    Mission triage("T-01", "Hilltop Camp", 5);
    check(!allocateSupply(rollbackDepot, "KIT", 2, triage, 8), "Medical triage rejects priority below threshold");
    check(allocateSupply(rollbackDepot, "KIT", 2, triage, 10) && triage.priority() == 10,
          "Friend-class emergency triage override");
    Mission cancelled("C-01", "Temporary Shelter", 3);
    cancelled.markCancelled();
    check(cancelled.status() == MissionStatus::CANCELLED &&
          !allocateSupply(rollbackDepot, "KIT", 1, cancelled),
          "Mission cancellation prevents later allocation");

    HybridMobileMedicalUnit hybrid("HYB-TEST", 2.0, 100.0);
    ReliefVehicle* hybridBase = &hybrid;
    TransportVehicle* transportBase = hybridBase;
    check(transportBase != NULL, "Virtual inheritance produces an accessible shared transport base");

    const Corridor land("LAND-T", CorridorKind::LAND, 20.0, true, 10U);
    const Corridor water("WATER-T", CorridorKind::WATER, 15.0, true, 20U);
    check(throwsAs<RouteCompatibilityException>([&] { hybrid.evaluateRoute(land); }),
          "Hybrid vehicle rejects unsupported land corridor");
    check(hybrid.evaluateRoute(water).mode == "WATER", "Hybrid vehicle dispatches through water branch");

    DistributionDepot depot("Transactional Depot");
    depot += ReliefCargo("WATER-20L", "DrinkingWater", 50, 20.0, 7);
    GroundConvoy truck("TRK-TEST", 3.0, 80.0);
    Mission mission("M-TEST", "North Sector", 8);
    const Corridor blocked("BLOCKED-T", CorridorKind::LAND, 10.0, false, 30U);
    const std::string auditPath = "erl_hub_selftest_audit.bin";
    std::remove(auditPath.c_str());
    check(throwsAs<DamagedCorridorException>([&] {
        DispatchCoordinator::dispatch(depot, "WATER-20L", 10, mission, truck, blocked, auditPath);
    }) && depot.unitsAvailable("WATER-20L") == 50 && mission.status() == MissionStatus::PENDING &&
       truck.manifest().empty(), "Failed route validation leaves inventory, mission and vehicle unchanged");

    const Corridor valid("LAND-VALID", CorridorKind::LAND, 15.0, true, 12U);
    const std::string invalidAuditPath = "missing_directory/audit.bin";
    check(throwsAs<std::runtime_error>([&] {
        DispatchCoordinator::dispatch(depot, "WATER-20L", 10, mission, truck, valid, invalidAuditPath);
    }) && depot.unitsAvailable("WATER-20L") == 50 && mission.status() == MissionStatus::PENDING,
       "Audit write failure rolls back staged depot deduction");

    DispatchCoordinator::dispatch(depot, "WATER-20L", 10, mission, truck, valid, auditPath);
    const std::vector<AuditRecord> records = BinaryAuditStore::load(auditPath);
    check(depot.unitsAvailable("WATER-20L") == 40 && mission.status() == MissionStatus::DISPATCHED &&
          truck.manifest().size() == 1 && records.size() == 1,
          "Successful end-to-end dispatch commits stock, manifest, mission and audit");
    check(throwsAs<MissionStateException>([&] {
        DispatchCoordinator::dispatch(depot, "WATER-20L", 1, mission, truck, valid, auditPath);
    }), "Duplicate dispatch is rejected after mission and vehicle leave READY state");

    // Corrupt one payload byte; the record checksum must reject the modified file.
    const std::string corruptPath = "erl_hub_selftest_corrupt.bin";
    {
        std::ifstream source(auditPath.c_str(), std::ios::binary);
        std::ofstream target(corruptPath.c_str(), std::ios::binary | std::ios::trunc);
        target << source.rdbuf();
    }
    {
        std::fstream corrupt(corruptPath.c_str(), std::ios::in | std::ios::out | std::ios::binary);
        corrupt.seekg(20, std::ios::beg);
        char byte = 0;
        corrupt.read(&byte, 1);
        corrupt.clear();
        corrupt.seekp(20, std::ios::beg);
        byte = static_cast<char>(byte ^ 0x01);
        corrupt.write(&byte, 1);
    }
    check(throwsAs<AuditCorruptionException>([&] { BinaryAuditStore::load(corruptPath); }),
          "Binary audit checksum detects tampering/corruption");

    std::vector<Mission> queueItems;
    queueItems.push_back(Mission("Q-LOW", "Zone L", 3, 100));
    queueItems.push_back(Mission("Q-HIGH", "Zone H", 9, 200));
    std::sort(queueItems.begin(), queueItems.end(), UrgentMedicalFirst());
    PriorityDispatchQueue<Mission, DispatchQueueCompare> queue;
    queue.push(queueItems[0]);
    queue.push(queueItems[1]);
    check(queue.pop().id() == "Q-HIGH", "STL sorting functor and generic priority queue order urgent mission first");

    check(throwsAs<CargoOverweightException>([&] {
        GroundConvoy small("TRK-SMALL", 0.01, 80.0);
        small.loadCargo(ReliefCargo("STONE", "RescueStone", 100, 20.0, 2));
    }), "Payload capacity guard rejects overweight cargo");

    std::remove(auditPath.c_str());
    std::remove(corruptPath.c_str());
    std::cout << std::string(64, '-') << '\n'
              << "Tests passed: " << testsPassed << " / " << testsRun << '\n';
    return testsPassed == testsRun ? 0 : 1;
}

int runDemonstration() {
    using namespace ReliefOps;
    using namespace ReliefOps::Core;
    using namespace ReliefOps::Inventory;
    using namespace ReliefOps::Logistics;

    std::cout << "===============================================================\n"
              << " ERL-HUB | MULTI-AGENCY EMERGENCY RELIEF LOGISTICS SIMULATOR\n"
              << "===============================================================\n\n";

    const std::string auditPath = "erl_hub_audit.bin";
    std::remove(auditPath.c_str()); // clean-run demonstration for reproducible sample output.

    DistributionDepot centralDepot("Central Relief Distribution Depot");
    centralDepot += ReliefCargo("WATER-20L", "DrinkingWater", 100, 20.0, 7);
    centralDepot += ReliefCargo("BLANKET", "ThermalBlanket", 80, 1.2, 4);
    centralDepot += ReliefCargo("MED-TRAUMA", "TraumaKit", 25, 3.5, 10);
    centralDepot += ReliefCargo("FOOD-KIT", "FamilyRationKit", 60, 4.0, 6);

    Mission routine("M-101", "North Sector", 5, 1000);
    Mission medical("M-102", "Hilltop Medical Camp", 8, 900);
    Mission groundDispatch("M-103", "North Relief Corridor", 8, 1100);
    Mission hybridDispatch("M-104", "Flood-Isolated Clinic", 10, 850);

    allocateSupply(centralDepot, "WATER-20L", 10, routine);
    allocateSupply(centralDepot, "MED-TRAUMA", 4, medical, 10);

    std::cout << "[1] ROUTINE AND PRIORITY ALLOCATION\n"
              << "Routine " << routine.id() << " -> " << toString(routine.status())
              << " | units=" << routine.allocatedUnits() << '\n'
              << "Triage  " << medical.id() << " -> " << toString(medical.status())
              << " | priority=" << medical.priority() << " | units=" << medical.allocatedUnits() << '\n';

    std::cout << "\n[2] DEPOT STOCK AFTER ALLOCATION\n";
    printInventoryTable(std::cout, centralDepot.snapshot());

    std::stringstream cargoInput("TENT ThermalTent 12 4.5 6");
    ReliefCargo parsedCargo;
    cargoInput >> parsedCargo;
    std::cout << "\n[3] STREAM AND DEEP-COPY CHECK\n"
              << "Parsed cargo: " << parsedCargo << '\n';
    ReliefManifest original(1);
    original += ReliefCargo("WATER-20L", "DrinkingWater", 20, 20.0, 7);
    ReliefManifest copied(original);
    copied += parsedCargo;
    std::cout << "Original entries=" << original.size() << " | copied entries=" << copied.size()
              << " | original weight=" << std::fixed << std::setprecision(3)
              << original.totalWeightTonnes() << " t\n";

    std::vector<std::unique_ptr<ReliefVehicle> > fleet;
    fleet.push_back(std::unique_ptr<ReliefVehicle>(new GroundConvoy("TRK-01", 5.0, 120.0)));
    fleet.push_back(std::unique_ptr<ReliefVehicle>(new AerialTransport("AIR-01", 2.0, 250.0)));
    fleet.push_back(std::unique_ptr<ReliefVehicle>(new AmphibiousCraft("BOAT-01", 4.0, 80.0)));
    fleet.push_back(std::unique_ptr<ReliefVehicle>(new HybridMobileMedicalUnit("HYB-01", 1.5, 180.0)));

    std::unordered_map<std::string, Corridor> corridors;
    corridors.insert(std::make_pair("NORTH-LAND", Corridor("NORTH-LAND", CorridorKind::LAND, 42.0, true, 18U)));
    corridors.insert(std::make_pair("HILL-AIR", Corridor("HILL-AIR", CorridorKind::AIR, 58.0, true, 22U)));
    corridors.insert(std::make_pair("RIVER-WATER", Corridor("RIVER-WATER", CorridorKind::WATER, 16.0, true, 25U)));
    corridors.insert(std::make_pair("BLOCKED-LAND", Corridor("BLOCKED-LAND", CorridorKind::LAND, 12.0, false, 45U)));

    const RouteAssessment landResult = DispatchCoordinator::dispatch(
        centralDepot, "WATER-20L", 20, groundDispatch, *fleet[0],
        corridors.at("NORTH-LAND"), auditPath);
    const RouteAssessment hybridResult = DispatchCoordinator::dispatch(
        centralDepot, "MED-TRAUMA", 3, hybridDispatch, *fleet[3],
        corridors.at("HILL-AIR"), auditPath);

    std::cout << "\n[4] TRANSACTIONAL DISPATCH\n"
              << groundDispatch.id() << " -> " << landResult.description
              << " | fuel=" << std::setprecision(2) << landResult.requiredFuelLitres << " L\n"
              << hybridDispatch.id() << " -> " << hybridResult.description
              << " | fuel=" << hybridResult.requiredFuelLitres << " L\n"
              << "Depot water remaining=" << centralDepot.unitsAvailable("WATER-20L")
              << " | trauma kits remaining=" << centralDepot.unitsAvailable("MED-TRAUMA") << '\n';

    std::cout << "\n[5] RUNTIME POLYMORPHISM THROUGH BASE POINTERS\n";
    const char* corridorIds[] = { "NORTH-LAND", "HILL-AIR", "RIVER-WATER", "RIVER-WATER" };
    for (std::size_t i = 0; i < fleet.size(); ++i) {
        try {
            const RouteAssessment assessment = fleet[i]->evaluateRoute(corridors.at(corridorIds[i]));
            std::cout << column(10) << fleet[i]->vehicleId() << column(12)
                      << assessment.mode << column(22) << assessment.corridorId
                      << "risk=" << assessment.riskIndex << '\n';
        } catch (const std::exception& ex) {
            std::cout << fleet[i]->vehicleId() << " rejected route: " << ex.what() << '\n';
        }
    }

    std::cout << "\n[6] SAFETY EXCEPTION DEMONSTRATIONS\n";
    try { fleet[0]->evaluateRoute(corridors.at("BLOCKED-LAND")); }
    catch (const DamagedCorridorException& ex) { std::cout << "Blocked route guard: " << ex.what() << '\n'; }
    try {
        AerialTransport lowFuel("AIR-LOW", 1.0, 5.0);
        lowFuel.evaluateRoute(corridors.at("HILL-AIR"));
    } catch (const FuelDepletionException& ex) { std::cout << "Fuel guard: " << ex.what() << '\n'; }
    try { fleet[0]->evaluateRoute(corridors.at("HILL-AIR")); }
    catch (const RouteCompatibilityException& ex) { std::cout << "Mode guard: " << ex.what() << '\n'; }

    std::vector<Mission> missionBoard;
    missionBoard.push_back(routine);
    missionBoard.push_back(medical);
    missionBoard.push_back(groundDispatch);
    missionBoard.push_back(hybridDispatch);
    std::sort(missionBoard.begin(), missionBoard.end(), UrgentMedicalFirst());
    PriorityDispatchQueue<Mission, DispatchQueueCompare> dispatchQueue;
    std::for_each(missionBoard.begin(), missionBoard.end(),
        [&dispatchQueue](const Mission& mission) { dispatchQueue.push(mission); });
    std::cout << "\n[7] PRIORITY BOARD (std::sort + std::for_each + template queue)\n";
    for (std::vector<Mission>::const_iterator it = missionBoard.begin(); it != missionBoard.end(); ++it)
        std::cout << it->id() << " | priority=" << it->priority()
                  << " | status=" << toString(it->status()) << '\n';
    std::cout << "Queue next mission: " << dispatchQueue.pop().id() << '\n';

    const std::vector<AuditRecord> audit = BinaryAuditStore::load(auditPath);
    std::cout << "\n[8] VERSIONED BINARY AUDIT STORE\n"
              << "Format version=2 | verified records=" << audit.size()
              << " | file=" << auditPath << '\n';
    for (std::vector<AuditRecord>::const_iterator it = audit.begin(); it != audit.end(); ++it) {
        std::cout << "#" << it->sequence << " " << it->missionId << " / " << it->vehicleId
                  << " / " << it->action << " / " << (it->payloadGrams / 1000.0) << " kg\n";
    }

    const double distance = calculateDistanceKm(Coordinate(28.6139, 77.2090),
                                                Coordinate(30.3165, 78.0322));
    std::cout << "\n[9] NETWORK ANALYTICS\n"
              << "Illustrative Delhi-to-Dehradun great-circle distance=" << std::setprecision(1)
              << distance << " km\n"
              << "Active vehicle objects=" << TransportVehicle::activeVehicleCount() << '\n'
              << "Successful dispatches=" << TransportVehicle::successfulDispatchCount() << '\n'
              << "Cumulative dispatched payload=" << std::setprecision(4)
              << TransportVehicle::totalDispatchedTonnes() << " tonnes\n";

    fleet.clear();
    std::cout << "Active vehicle objects after RAII cleanup="
              << TransportVehicle::activeVehicleCount() << '\n'
              << "Simulation completed. All data shown is synthetic.\n";
    return 0;
}

} // anonymous namespace

int main(int argc, char* argv[]) {
    try {
        if (argc > 1 && std::string(argv[1]) == "--self-test") return runSelfTests();
        return runDemonstration();
    } catch (const std::exception& ex) {
        std::cerr << "FATAL: " << ex.what() << '\n';
        return 1;
    }
}
