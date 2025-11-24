#include "grasp_tracker/fp_interface.hpp"

#include <filesystem>
#include <regex>
#include <iostream>

namespace fs = std::filesystem;
using inference_core::CreateTrtInferCore;
using detection_6d::CreateFoundationPoseModel;
using detection_6d::CreateAssimpMeshLoader;

namespace grasp_tracker
{

static bool hasMeshExtension(const std::string &filename)
{
  static const std::regex pattern(".*\\.(obj|ply|stl)$", std::regex_constants::icase);
  return std::regex_match(filename, pattern);
}

bool FoundationPoseInterface::Initialize(const std::string &package_root_dir,
                                         const Eigen::Matrix3f &camera_intrinsic)
{
  camera_K_ = camera_intrinsic;

  const std::string models_dir = package_root_dir + "/models";
  const std::string meshes_dir = package_root_dir + "/meshes";

  // Log once before loading engine files
  std::cout << "[FoundationPoseInterface] Loading engines from: " << models_dir << std::endl;

  if (!createEngines(models_dir))
  {
    return false;
  }

  if (!loadMeshesFromDirectory(meshes_dir))
  {
    return false;
  }

  // Engines created in createEngines; store them locally until model is constructed
  // To avoid keeping them as members, we recreate here with the known paths for clarity
  const std::string refiner_engine_path = models_dir + "/refiner_hwc_dynamic_fp16.engine";
  const std::string scorer_engine_path  = models_dir + "/scorer_hwc_dynamic_fp16.engine";

  auto refiner_core = CreateTrtInferCore(refiner_engine_path,
                                         {{"transf_input", {252, 160, 160, 6}},
                                          {"render_input", {252, 160, 160, 6}}},
                                         {{"trans", {252, 3}}, {"rot", {252, 3}}},
                                         1);
  auto scorer_core  = CreateTrtInferCore(scorer_engine_path,
                                         {{"transf_input", {252, 160, 160, 6}},
                                          {"render_input", {252, 160, 160, 6}}},
                                         {{"scores", {252, 1}}},
                                         1);

  if (!refiner_core || !scorer_core)
  {
    return false;
  }

  model_ = CreateFoundationPoseModel(refiner_core, scorer_core, mesh_loaders_, camera_K_);
  if (!model_)
  {
    return false;
  }
  return true;
}

bool FoundationPoseInterface::Register(const cv::Mat &rgb,
                                       const cv::Mat &depth,
                                       const cv::Mat &mask,
                                       const std::string &object_name,
                                       Eigen::Matrix4f &out_pose,
                                       int refine_iterations) const
{
  if (!model_)
  {
    return false;
  }
  return model_->Register(rgb, depth, mask, object_name, out_pose, refine_iterations);
}

bool FoundationPoseInterface::Track(const cv::Mat &rgb,
                                    const cv::Mat &depth,
                                    const Eigen::Matrix4f &prev_pose,
                                    const std::string &object_name,
                                    Eigen::Matrix4f &out_pose) const
{
  if (!model_)
  {
    return false;
  }
  return model_->Track(rgb, depth, prev_pose, object_name, out_pose);
}

bool FoundationPoseInterface::loadMeshesFromDirectory(const std::string &meshes_dir)
{
  mesh_loaders_.clear();

  if (!fs::exists(meshes_dir) || !fs::is_directory(meshes_dir))
  {
    return true; // not fatal; allow zero-mesh use cases
  }

  for (const auto &entry : fs::directory_iterator(meshes_dir))
  {
    if (!entry.is_regular_file())
      continue;

    const auto path = entry.path();
    const std::string filename = path.filename().string();
    if (!hasMeshExtension(filename))
      continue;

    const std::string name = path.stem().string();
    try
    {
      auto loader = CreateAssimpMeshLoader(name, path.string());
      if (loader)
      {
        mesh_loaders_.push_back(loader);
      }
    }
    catch (const std::exception &e)
    {
      (void)e; // suppress unused warning in non-logging build
    }
  }

  return true;
}

bool FoundationPoseInterface::createEngines(const std::string &models_dir)
{
  const std::string refiner_engine_path = models_dir + "/refiner_hwc_dynamic_fp16.engine";
  const std::string scorer_engine_path  = models_dir + "/scorer_hwc_dynamic_fp16.engine";

  if (!fs::exists(refiner_engine_path))
  {
    return false;
  }
  if (!fs::exists(scorer_engine_path))
  {
    return false;
  }
  return true;
}

} // namespace grasp_tracker

