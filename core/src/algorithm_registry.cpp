#include "location_sdk/algorithm_registry.hpp"

#include <iterator>
#include <utility>

namespace location_sdk {

AlgorithmRegistry& AlgorithmRegistry::instance() {
  static AlgorithmRegistry registry;
  return registry;
}

AlgorithmRegistry::AlgorithmRegistry() { register_builtin_algorithms(*this); }

void AlgorithmRegistry::register_outlier(const std::string& name, const std::string& description,
                                         OutlierFactory factory, bool is_default) {
  if (name.empty() || !factory) return;
  std::lock_guard<std::mutex> lock(mutex_);
  outlier_factories_[name] = std::move(factory);
  outlier_descriptions_[name] = description;
  if (is_default || outlier_default_.empty()) outlier_default_ = name;
}

void AlgorithmRegistry::register_fusion(const std::string& name, const std::string& description,
                                        FusionFactory factory, bool is_default) {
  if (name.empty() || !factory) return;
  std::lock_guard<std::mutex> lock(mutex_);
  fusion_factories_[name] = std::move(factory);
  fusion_descriptions_[name] = description;
  if (is_default || fusion_default_.empty()) fusion_default_ = name;
}

void AlgorithmRegistry::register_filter(const std::string& name, const std::string& description,
                                        FilterFactory factory, bool is_default) {
  if (name.empty() || !factory) return;
  std::lock_guard<std::mutex> lock(mutex_);
  filter_factories_[name] = std::move(factory);
  filter_descriptions_[name] = description;
  if (is_default || filter_default_.empty()) filter_default_ = name;
}

void AlgorithmRegistry::register_pdr(const std::string& name, const std::string& description,
                                     PdrFactory factory, bool is_default) {
  if (name.empty() || !factory) return;
  std::lock_guard<std::mutex> lock(mutex_);
  pdr_factories_[name] = std::move(factory);
  pdr_descriptions_[name] = description;
  if (is_default || pdr_default_.empty()) pdr_default_ = name;
}

void AlgorithmRegistry::register_geofence(const std::string& name, const std::string& description,
                                          GeofenceFactory factory, bool is_default) {
  if (name.empty() || !factory) return;
  std::lock_guard<std::mutex> lock(mutex_);
  geofence_factories_[name] = std::move(factory);
  geofence_descriptions_[name] = description;
  if (is_default || geofence_default_.empty()) geofence_default_ = name;
}

void AlgorithmRegistry::register_correction(const std::string& name, const std::string& description,
                                            CorrectionFactory factory, bool is_default) {
  if (name.empty() || !factory) return;
  std::lock_guard<std::mutex> lock(mutex_);
  correction_factories_[name] = std::move(factory);
  correction_descriptions_[name] = description;
  if (is_default || correction_default_.empty()) correction_default_ = name;
}

void AlgorithmRegistry::register_source_policy(const std::string& name, const std::string& description,
                                               SourcePolicyFactory factory, bool is_default) {
  if (name.empty() || !factory) return;
  std::lock_guard<std::mutex> lock(mutex_);
  source_policy_factories_[name] = std::move(factory);
  source_policy_descriptions_[name] = description;
  if (is_default || source_policy_default_.empty()) source_policy_default_ = name;
}

void AlgorithmRegistry::register_indoor(const std::string& name, const std::string& description,
                                        IndoorFactory factory, bool is_default) {
  if (name.empty() || !factory) return;
  std::lock_guard<std::mutex> lock(mutex_);
  indoor_factories_[name] = std::move(factory);
  indoor_descriptions_[name] = description;
  if (is_default || indoor_default_.empty()) indoor_default_ = name;
}

void AlgorithmRegistry::register_integrity(const std::string& name, const std::string& description,
                                           IntegrityFactory factory, bool is_default) {
  if (name.empty() || !factory) return;
  std::lock_guard<std::mutex> lock(mutex_);
  integrity_factories_[name] = std::move(factory);
  integrity_descriptions_[name] = description;
  if (is_default || integrity_default_.empty()) integrity_default_ = name;
}

std::unique_ptr<OutlierAlgorithm> AlgorithmRegistry::create_outlier(const std::string& name,
                                                                     const OutlierConfig& config) const {
  OutlierFactory factory;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string& selected = name.empty() ? outlier_default_ : name;
    const auto it = outlier_factories_.find(selected);
    if (it == outlier_factories_.end()) return nullptr;
    factory = it->second;
  }
  return factory ? factory(config) : nullptr;
}

std::unique_ptr<FusionAlgorithm> AlgorithmRegistry::create_fusion(const std::string& name,
                                                                   const FusionConfig& config) const {
  FusionFactory factory;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string& selected = name.empty() ? fusion_default_ : name;
    const auto it = fusion_factories_.find(selected);
    if (it == fusion_factories_.end()) return nullptr;
    factory = it->second;
  }
  return factory ? factory(config) : nullptr;
}

std::unique_ptr<FilterAlgorithm> AlgorithmRegistry::create_filter(const std::string& name,
                                                                   const KalmanConfig& config) const {
  FilterFactory factory;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string& selected = name.empty() ? filter_default_ : name;
    const auto it = filter_factories_.find(selected);
    if (it == filter_factories_.end()) return nullptr;
    factory = it->second;
  }
  return factory ? factory(config) : nullptr;
}

std::unique_ptr<PdrAlgorithm> AlgorithmRegistry::create_pdr(const std::string& name,
                                                             const PdrConfig& config) const {
  PdrFactory factory;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string& selected = name.empty() ? pdr_default_ : name;
    const auto it = pdr_factories_.find(selected);
    if (it == pdr_factories_.end()) return nullptr;
    factory = it->second;
  }
  return factory ? factory(config) : nullptr;
}

std::unique_ptr<GeofenceAlgorithm> AlgorithmRegistry::create_geofence(
    const std::string& name, const Geofence& fence, const GeofenceConfig& config) const {
  GeofenceFactory factory;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string& selected = name.empty() ? geofence_default_ : name;
    const auto it = geofence_factories_.find(selected);
    if (it == geofence_factories_.end()) return nullptr;
    factory = it->second;
  }
  return factory ? factory(fence, config) : nullptr;
}

std::unique_ptr<CorrectionAlgorithm> AlgorithmRegistry::create_correction(
    const std::string& name, const CorrectionConfig& config) const {
  CorrectionFactory factory;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string& selected = name.empty() ? correction_default_ : name;
    const auto it = correction_factories_.find(selected);
    if (it == correction_factories_.end()) return nullptr;
    factory = it->second;
  }
  return factory ? factory(config) : nullptr;
}

std::unique_ptr<SourcePolicyAlgorithm> AlgorithmRegistry::create_source_policy(
    const std::string& name, const SourcePolicyConfig& config) const {
  SourcePolicyFactory factory;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string& selected = name.empty() ? source_policy_default_ : name;
    const auto it = source_policy_factories_.find(selected);
    if (it == source_policy_factories_.end()) return nullptr;
    factory = it->second;
  }
  return factory ? factory(config) : nullptr;
}

std::unique_ptr<IndoorAlgorithm> AlgorithmRegistry::create_indoor(const std::string& name,
                                                                   const IndoorConfig& config) const {
  IndoorFactory factory;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string& selected = name.empty() ? indoor_default_ : name;
    const auto it = indoor_factories_.find(selected);
    if (it == indoor_factories_.end()) return nullptr;
    factory = it->second;
  }
  return factory ? factory(config) : nullptr;
}

std::unique_ptr<IntegrityAlgorithm> AlgorithmRegistry::create_integrity(
    const std::string& name, const IntegrityConfig& config) const {
  IntegrityFactory factory;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string& selected = name.empty() ? integrity_default_ : name;
    const auto it = integrity_factories_.find(selected);
    if (it == integrity_factories_.end()) return nullptr;
    factory = it->second;
  }
  return factory ? factory(config) : nullptr;
}

std::string AlgorithmRegistry::default_name(AlgorithmCategory category) const {
  std::lock_guard<std::mutex> lock(mutex_);
  switch (category) {
    case AlgorithmCategory::kOutlier:
      return outlier_default_;
    case AlgorithmCategory::kFusion:
      return fusion_default_;
    case AlgorithmCategory::kFilter:
      return filter_default_;
    case AlgorithmCategory::kPdr:
      return pdr_default_;
    case AlgorithmCategory::kGeofence:
      return geofence_default_;
    case AlgorithmCategory::kCorrection:
      return correction_default_;
    case AlgorithmCategory::kSourcePolicy:
      return source_policy_default_;
    case AlgorithmCategory::kIndoor:
      return indoor_default_;
    case AlgorithmCategory::kIntegrity:
      return integrity_default_;
  }
  return {};
}

bool AlgorithmRegistry::has(AlgorithmCategory category, const std::string& name) const {
  std::lock_guard<std::mutex> lock(mutex_);
  switch (category) {
    case AlgorithmCategory::kOutlier:
      return outlier_factories_.find(name) != outlier_factories_.end();
    case AlgorithmCategory::kFusion:
      return fusion_factories_.find(name) != fusion_factories_.end();
    case AlgorithmCategory::kFilter:
      return filter_factories_.find(name) != filter_factories_.end();
    case AlgorithmCategory::kPdr:
      return pdr_factories_.find(name) != pdr_factories_.end();
    case AlgorithmCategory::kGeofence:
      return geofence_factories_.find(name) != geofence_factories_.end();
    case AlgorithmCategory::kCorrection:
      return correction_factories_.find(name) != correction_factories_.end();
    case AlgorithmCategory::kSourcePolicy:
      return source_policy_factories_.find(name) != source_policy_factories_.end();
    case AlgorithmCategory::kIndoor:
      return indoor_factories_.find(name) != indoor_factories_.end();
    case AlgorithmCategory::kIntegrity:
      return integrity_factories_.find(name) != integrity_factories_.end();
  }
  return false;
}

std::vector<AlgorithmDescriptor> AlgorithmRegistry::list(AlgorithmCategory category) const {
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<AlgorithmDescriptor> out;
  auto append = [&out, category](const auto& factories, const auto& descriptions,
                                 const std::string& default_name) {
    for (const auto& entry : factories) {
      AlgorithmDescriptor descriptor;
      descriptor.category = category;
      descriptor.name = entry.first;
      const auto desc = descriptions.find(entry.first);
      if (desc != descriptions.end()) descriptor.description = desc->second;
      descriptor.is_default = !default_name.empty() && entry.first == default_name;
      out.push_back(std::move(descriptor));
    }
  };
  switch (category) {
    case AlgorithmCategory::kOutlier:
      append(outlier_factories_, outlier_descriptions_, outlier_default_);
      break;
    case AlgorithmCategory::kFusion:
      append(fusion_factories_, fusion_descriptions_, fusion_default_);
      break;
    case AlgorithmCategory::kFilter:
      append(filter_factories_, filter_descriptions_, filter_default_);
      break;
    case AlgorithmCategory::kPdr:
      append(pdr_factories_, pdr_descriptions_, pdr_default_);
      break;
    case AlgorithmCategory::kGeofence:
      append(geofence_factories_, geofence_descriptions_, geofence_default_);
      break;
    case AlgorithmCategory::kCorrection:
      append(correction_factories_, correction_descriptions_, correction_default_);
      break;
    case AlgorithmCategory::kSourcePolicy:
      append(source_policy_factories_, source_policy_descriptions_, source_policy_default_);
      break;
    case AlgorithmCategory::kIndoor:
      append(indoor_factories_, indoor_descriptions_, indoor_default_);
      break;
    case AlgorithmCategory::kIntegrity:
      append(integrity_factories_, integrity_descriptions_, integrity_default_);
      break;
  }
  return out;
}

std::vector<AlgorithmDescriptor> AlgorithmRegistry::list_all() const {
  std::vector<AlgorithmDescriptor> all;
  for (const AlgorithmCategory category : {AlgorithmCategory::kOutlier, AlgorithmCategory::kFusion,
                                           AlgorithmCategory::kFilter, AlgorithmCategory::kPdr,
                                           AlgorithmCategory::kGeofence, AlgorithmCategory::kCorrection,
                                           AlgorithmCategory::kSourcePolicy, AlgorithmCategory::kIndoor,
                                           AlgorithmCategory::kIntegrity}) {
    std::vector<AlgorithmDescriptor> entries = list(category);
    all.insert(all.end(), std::make_move_iterator(entries.begin()),
               std::make_move_iterator(entries.end()));
  }
  return all;
}

}  // namespace location_sdk
