#pragma once

#include <memory>
#include <string>
#include <vector>
#include <unordered_map>
#include <Eigen/Dense>
#include <opencv2/core.hpp>

#include "detection_6d_foundationpose/foundationpose.hpp"
#include "detection_6d_foundationpose/mesh_loader.hpp"
// Forward declare to avoid forcing external headers on dependents
namespace inference_core { class BaseInferCore; std::shared_ptr<BaseInferCore> CreateTrtInferCore(
    std::string model_path,
    const std::unordered_map<std::string, std::vector<uint64_t>> &input_blobs_shape,
    const std::unordered_map<std::string, std::vector<uint64_t>> &output_blobs_shape,
    const int mem_buf_size);
}

namespace grasp_tracker
{

class FoundationPoseInterface
{
public:
  FoundationPoseInterface() = default;

  // Initialize engines and meshes from the given package root directory.
  // Expects engines at: <pkg_root>/models/{refiner_hwc_dynamic_fp16.engine, scorer_hwc_dynamic_fp16.engine}
  // Loads all meshes in: <pkg_root>/meshes (files with extensions: .obj, .ply, .stl)
  bool Initialize(const std::string &package_root_dir, const Eigen::Matrix3f &camera_intrinsic);

  // Accessors
  inline std::shared_ptr<detection_6d::Base6DofDetectionModel> GetModel() const { return model_; }
  inline const std::vector<std::shared_ptr<detection_6d::BaseMeshLoader>> &GetMeshLoaders() const
  {
    return mesh_loaders_;
  }

  inline const Eigen::Matrix3f &GetCameraK() const { return camera_K_; }

  // Convenience wrappers (no state changes stored)
  bool Register(const cv::Mat &rgb,
                const cv::Mat &depth,
                const cv::Mat &mask,
                const std::string &object_name,
                Eigen::Matrix4f &out_pose,
                int refine_iterations = 1) const;

  bool Track(const cv::Mat &rgb,
             const cv::Mat &depth,
             const Eigen::Matrix4f &prev_pose,
             const std::string &object_name,
             Eigen::Matrix4f &out_pose) const;

private:
  bool loadMeshesFromDirectory(const std::string &meshes_dir);
  bool createEngines(const std::string &models_dir);

private:
  std::shared_ptr<detection_6d::Base6DofDetectionModel> model_;
  std::vector<std::shared_ptr<detection_6d::BaseMeshLoader>> mesh_loaders_;
  Eigen::Matrix3f camera_K_ = Eigen::Matrix3f::Identity();
};

} // namespace grasp_tracker

