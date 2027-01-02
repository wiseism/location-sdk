#pragma once

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "location_sdk/algorithm.hpp"

namespace location_sdk {

class AlgorithmRegistry;
void register_builtin_algorithms(AlgorithmRegistry& registry);

/// Central plugin registry for the positioning SDK.
///
/// Built-in algorithms are registered lazily on first access. Applications can
/// register custom implementations from C++ before creating an engine, then
/// select them by name through EngineConfig or the C ABI string-based factory.
class AlgorithmRegistry {
 public:
  using OutlierFactory = std::function<std::unique_ptr<OutlierAlgorithm>(const OutlierConfig&)>;
  using FusionFactory = std::function<std::unique_ptr<FusionAlgorithm>(const FusionConfig&)>;
  using FilterFactory = std::function<std::unique_ptr<FilterAlgorithm>(const KalmanConfig&)>;
  using PdrFactory = std::function<std::unique_ptr<PdrAlgorithm>(const PdrConfig&)>;
  using GeofenceFactory =
      std::function<std::unique_ptr<GeofenceAlgorithm>(const Geofence&, const GeofenceConfig&)>;
  using CorrectionFactory = std::function<std::unique_ptr<CorrectionAlgorithm>(const CorrectionConfig&)>;
  using SourcePolicyFactory = std::function<std::unique_ptr<SourcePolicyAlgorithm>(const SourcePolicyConfig&)>;
  using IndoorFactory = std::function<std::unique_ptr<IndoorAlgorithm>(const IndoorConfig&)>;
  using IntegrityFactory = std::function<std::unique_ptr<IntegrityAlgorithm>(const IntegrityConfig&)>;

  static AlgorithmRegistry& instance();

  void register_outlier(const std::string& name, const std::string& description, OutlierFactory factory,
                        bool is_default = false);
  void register_fusion(const std::string& name, const std::string& description, FusionFactory factory,
                       bool is_default = false);
  void register_filter(const std::string& name, const std::string& description, FilterFactory factory,
                       bool is_default = false);
  void register_pdr(const std::string& name, const std::string& description, PdrFactory factory,
                    bool is_default = false);
  void register_geofence(const std::string& name, const std::string& description,
                         GeofenceFactory factory, bool is_default = false);
  void register_correction(const std::string& name, const std::string& description,
                           CorrectionFactory factory, bool is_default = false);
  void register_source_policy(const std::string& name, const std::string& description,
                              SourcePolicyFactory factory, bool is_default = false);
  void register_indoor(const std::string& name, const std::string& description,
                       IndoorFactory factory, bool is_default = false);
  void register_integrity(const std::string& name, const std::string& description,
                          IntegrityFactory factory, bool is_default = false);

  std::unique_ptr<OutlierAlgorithm> create_outlier(const std::string& name,
                                                    const OutlierConfig& config) const;
  std::unique_ptr<FusionAlgorithm> create_fusion(const std::string& name,
                                                  const FusionConfig& config) const;
  std::unique_ptr<FilterAlgorithm> create_filter(const std::string& name,
                                                  const KalmanConfig& config) const;
  std::unique_ptr<PdrAlgorithm> create_pdr(const std::string& name, const PdrConfig& config) const;
  std::unique_ptr<GeofenceAlgorithm> create_geofence(const std::string& name, const Geofence& fence,
                                                      const GeofenceConfig& config) const;
  std::unique_ptr<CorrectionAlgorithm> create_correction(const std::string& name,
                                                         const CorrectionConfig& config) const;
  std::unique_ptr<SourcePolicyAlgorithm> create_source_policy(const std::string& name,
                                                              const SourcePolicyConfig& config) const;
  std::unique_ptr<IndoorAlgorithm> create_indoor(const std::string& name,
                                                 const IndoorConfig& config) const;
  std::unique_ptr<IntegrityAlgorithm> create_integrity(const std::string& name,
                                                       const IntegrityConfig& config) const;

  std::string default_name(AlgorithmCategory category) const;
  bool has(AlgorithmCategory category, const std::string& name) const;
  std::vector<AlgorithmDescriptor> list(AlgorithmCategory category) const;
  std::vector<AlgorithmDescriptor> list_all() const;

 private:
  AlgorithmRegistry();
  friend void register_builtin_algorithms(AlgorithmRegistry& registry);

  mutable std::mutex mutex_;
  std::map<std::string, OutlierFactory> outlier_factories_;
  std::map<std::string, std::string> outlier_descriptions_;
  std::string outlier_default_;
  std::map<std::string, FusionFactory> fusion_factories_;
  std::map<std::string, std::string> fusion_descriptions_;
  std::string fusion_default_;
  std::map<std::string, FilterFactory> filter_factories_;
  std::map<std::string, std::string> filter_descriptions_;
  std::string filter_default_;
  std::map<std::string, PdrFactory> pdr_factories_;
  std::map<std::string, std::string> pdr_descriptions_;
  std::string pdr_default_;
  std::map<std::string, GeofenceFactory> geofence_factories_;
  std::map<std::string, std::string> geofence_descriptions_;
  std::string geofence_default_;
  std::map<std::string, CorrectionFactory> correction_factories_;
  std::map<std::string, std::string> correction_descriptions_;
  std::string correction_default_;
  std::map<std::string, SourcePolicyFactory> source_policy_factories_;
  std::map<std::string, std::string> source_policy_descriptions_;
  std::string source_policy_default_;
  std::map<std::string, IndoorFactory> indoor_factories_;
  std::map<std::string, std::string> indoor_descriptions_;
  std::string indoor_default_;
  std::map<std::string, IntegrityFactory> integrity_factories_;
  std::map<std::string, std::string> integrity_descriptions_;
  std::string integrity_default_;
};

}  // namespace location_sdk
