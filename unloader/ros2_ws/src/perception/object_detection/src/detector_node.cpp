// rf_detr_node.cpp  (TensorRT RF-DETR → ROS 2) -------------------------------
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/image_encodings.hpp>
#include <vision_msgs/msg/detection2_d_array.hpp>
#include <vision_msgs/msg/object_hypothesis_with_pose.hpp>
#include <cv_bridge/cv_bridge.h>
#include <opencv2/opencv.hpp>
#include <ament_index_cpp/get_package_share_directory.hpp>
#include <NvInfer.h>
#include <cuda_runtime.h>
#include <yaml-cpp/yaml.h>

#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <sstream>
#include <algorithm>

#ifndef NV_TENSORRT_MAJOR
#error "TensorRT headers missing"
#endif
#if NV_TENSORRT_MAJOR < 10
#define TRT_IS_LEGACY 1
#else
#define TRT_IS_LEGACY 0
#endif

// ───────── helpers ───────────────────────────────────────────────────────────
namespace {
struct Buf { 
    void *dev{}, *host{}; 
    size_t bytes{}; 
};

inline void CUDA_CHECK(cudaError_t e) { 
    if (e != cudaSuccess) throw std::runtime_error(cudaGetErrorString(e)); 
}

inline void aligned_free(void* p) { 
    if (p) cudaFreeHost(p); 
}

int idx(const nvinfer1::ICudaEngine* e, const char* n) {
#if TRT_IS_LEGACY
    return e->getBindingIndex(n);
#else
    for (int i = 0; i < e->getNbIOTensors(); ++i)
        if (std::strcmp(e->getIOTensorName(i), n) == 0) return i;
    return -1;
#endif
}

bool isInput(const nvinfer1::ICudaEngine* e, const char* n) {
#if TRT_IS_LEGACY
    return e->bindingIsInput(idx(e, n));
#else
    return e->getTensorIOMode(n) == nvinfer1::TensorIOMode::kINPUT;
#endif
}

nvinfer1::Dims dims(const nvinfer1::ICudaEngine* e, const char* n) {
#if TRT_IS_LEGACY
    return e->getBindingDimensions(idx(e, n));
#else
    return e->getTensorShape(n);
#endif
}

nvinfer1::DataType dtype(const nvinfer1::ICudaEngine* e, const char* n) {
#if TRT_IS_LEGACY
    return e->getBindingDataType(idx(e, n));
#else
    return e->getTensorDataType(n);
#endif
}

// letter-box helper (same as RF-DETR repo)
cv::Mat letterbox(const cv::Mat& src, int dest, float& s, int& px, int& py) {
    int w = src.cols, h = src.rows; 
    s = float(dest) / std::max(w, h);
    int nw = int(w * s), nh = int(h * s); 
    px = (dest - nw) / 2; 
    py = (dest - nh) / 2;
    cv::Mat out(dest, dest, src.type(), cv::Scalar::all(114));
    cv::Mat r; 
    cv::resize(src, r, {nw, nh});
    r.copyTo(out(cv::Rect(px, py, nw, nh)));
    return out;
}

inline float iou_xyxy(float ax1, float ay1, float ax2, float ay2,
                      float bx1, float by1, float bx2, float by2) {
    float inter_x1 = std::max(ax1, bx1);
    float inter_y1 = std::max(ay1, by1);
    float inter_x2 = std::min(ax2, bx2);
    float inter_y2 = std::min(ay2, by2);
    float inter_w = std::max(0.0f, inter_x2 - inter_x1);
    float inter_h = std::max(0.0f, inter_y2 - inter_y1);
    float inter_area = inter_w * inter_h;
    float area_a = std::max(0.0f, ax2 - ax1) * std::max(0.0f, ay2 - ay1);
    float area_b = std::max(0.0f, bx2 - bx1) * std::max(0.0f, by2 - by1);
    float uni = area_a + area_b - inter_area;
    if (uni <= 0.0f) return 0.0f;
    return inter_area / uni;
}
} // namespace

class LoggerTRT : public nvinfer1::ILogger {
    void log(Severity s, const char* m) noexcept override {
        if (s <= Severity::kWARNING) RCLCPP_INFO(rclcpp::get_logger("TensorRT"), "%s", m);
    }
} g_log;

// ───────── node ──────────────────────────────────────────────────────────────
class RfDetrNode : public rclcpp::Node {
public:
    RfDetrNode() : Node("rf_detr_tensorrt_node") {
        declare_parameter("topic", "/camera/camera/color/image_raw");
        declare_parameter("model_name", "rfdetr");
        declare_parameter("conf_thres", 0.2);
        declare_parameter("overlap_thres", 0.5);
        declare_parameter("class_agnostic_nms", true);

        topic_ = get_parameter("topic").as_string();
        model_ = get_parameter("model_name").as_string();
        conf_ = get_parameter("conf_thres").as_double();
        overlap_ = get_parameter("overlap_thres").as_double();
        agnostic_nms_ = get_parameter("class_agnostic_nms").as_bool();

        std::string pkg = ament_index_cpp::get_package_share_directory("object_detection");
        loadYaml(pkg + "/models/" + model_ + ".yaml");
        loadEngine(pkg + "/models/" + model_ + ".engine");
        allocBufs();                      // sets input_wh_ & num_classes_

        sub_ = create_subscription<sensor_msgs::msg::Image>(
            topic_, 10, std::bind(&RfDetrNode::cb, this, std::placeholders::_1));
        det_pub_ = create_publisher<vision_msgs::msg::Detection2DArray>("/detections", 10);
        viz_pub_ = create_publisher<sensor_msgs::msg::Image>("/detections/image", 10);
    }
    
    ~RfDetrNode() {
        for (auto& b : buf_) aligned_free(b.second.host);
        if (stream_) cudaStreamDestroy(stream_);
    }

private:
    // params
    std::string topic_, model_; 
    double conf_;
    double overlap_{};
    bool agnostic_nms_{};
    int input_wh_ = 640, num_cls_ = 0; 
    std::vector<std::string> classes_;

    // TRT
    std::shared_ptr<nvinfer1::ICudaEngine> eng_;
    std::shared_ptr<nvinfer1::IExecutionContext> ctx_;
    cudaStream_t stream_{};
    std::map<std::string, Buf> buf_;

    // ROS I/O
    rclcpp::Subscription<sensor_msgs::msg::Image>::SharedPtr sub_;
    rclcpp::Publisher<vision_msgs::msg::Detection2DArray>::SharedPtr det_pub_;
    rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr viz_pub_;

    // ─── model info YAML
    void loadYaml(const std::string& y) {
        YAML::Node n = YAML::LoadFile(y);
        if (n["classes"])
            for (const auto& c : n["classes"]) classes_.push_back(c.as<std::string>());
        if (n["img_size"]) input_wh_ = n["img_size"].as<int>();   // fallback – may be overwritten
    }

    // ─── engine I/O
    void loadEngine(const std::string& p) {
        std::ifstream f(p, std::ios::binary); 
        if (!f) throw std::runtime_error("no engine");
        std::vector<char> blob((std::istreambuf_iterator<char>(f)), {});
        std::unique_ptr<nvinfer1::IRuntime> rt(nvinfer1::createInferRuntime(g_log));
        eng_.reset(rt->deserializeCudaEngine(blob.data(), blob.size()));
        ctx_.reset(eng_->createExecutionContext());
        CUDA_CHECK(cudaStreamCreate(&stream_));
    }
    
    void allocBufs() {
#if TRT_IS_LEGACY
        int nb = eng_->getNbBindings();
        for (int i = 0; i < nb; ++i) {
            const char* n = eng_->getBindingName(i);
#else
        int nb = eng_->getNbIOTensors();
        for (int i = 0; i < nb; ++i) {
            const char* n = eng_->getIOTensorName(i);
#endif
            auto d = dims(eng_.get(), n); 
            size_t vol = 1;
            for (int k = 0; k < d.nbDims; ++k) vol *= d.d[k];
            size_t bytes = vol * (dtype(eng_.get(), n) == nvinfer1::DataType::kFLOAT ? sizeof(float) : sizeof(int32_t));
            Buf b; 
            b.bytes = bytes;
            CUDA_CHECK(cudaHostAlloc(&b.host, bytes, cudaHostAllocDefault));
            CUDA_CHECK(cudaMalloc(&b.dev, bytes));
            buf_[n] = b;

            // auto-detect input size & class count
            if (std::strcmp(n, "input") == 0 && d.nbDims == 4) input_wh_ = d.d[2];
            if (std::strcmp(n, "labels") == 0 && d.nbDims == 3) num_cls_ = d.d[2];
        }
        // log bindings
        RCLCPP_INFO(get_logger(), "TensorRT bindings:");
        for (auto& kv : buf_) {
            auto d = dims(eng_.get(), kv.first.c_str());
            std::ostringstream os; 
            os << "(";
            for (int k = 0; k < d.nbDims; ++k) { 
                os << d.d[k]; 
                if (k + 1 < d.nbDims) os << ","; 
            }
            os << ")";
            RCLCPP_INFO(get_logger(), "  %-6s %s  %zu B", kv.first.c_str(), os.str().c_str(), kv.second.bytes);
        }
        if (num_cls_ && classes_.empty())
            classes_.resize(num_cls_, "cls-" + std::to_string(num_cls_));
    }

    // ─── callback
    void cb(const sensor_msgs::msg::Image::ConstSharedPtr msg) {
        auto cv_ptr = cv_bridge::toCvCopy(msg, sensor_msgs::image_encodings::BGR8);
        float s; 
        int px, py;
        cv::Mat lb = letterbox(cv_ptr->image, input_wh_, s, px, py);

        // HWC → CHW RGB float
        {   
            auto& b = buf_["input"]; 
            float* dst = (float*)b.host;
            for (int c = 0; c < 3; ++c)
                for (int y = 0; y < input_wh_; ++y)
                    for (int x = 0; x < input_wh_; ++x) {
                        cv::Vec3b pix = lb.at<cv::Vec3b>(y, x);
                        dst[(c * input_wh_ + y) * input_wh_ + x] = pix[2 - c] / 255.f;
                    }
            CUDA_CHECK(cudaMemcpyAsync(b.dev, b.host, b.bytes, cudaMemcpyHostToDevice, stream_));
        }

        // inference
#if TRT_IS_LEGACY
        std::vector<void*> bindings(eng_->getNbBindings());
        for (auto& kv : buf_) bindings[idx(eng_.get(), kv.first.c_str())] = kv.second.dev;
        ctx_->enqueueV2(bindings.data(), stream_, nullptr);
#else
        for (auto& kv : buf_) {
            if (isInput(eng_.get(), kv.first.c_str()))
                ctx_->setInputTensorAddress(kv.first.c_str(), kv.second.dev);
            else
                ctx_->setOutputTensorAddress(kv.first.c_str(), kv.second.dev);
        }
        ctx_->enqueueV3(stream_);
#endif
        // copy back
        const char* outs[]{"dets", "labels"};
        for (auto o : outs) {
            auto &b = buf_[o];
            CUDA_CHECK(cudaMemcpyAsync(b.host, b.dev, b.bytes, cudaMemcpyDeviceToHost, stream_));
        }
        CUDA_CHECK(cudaStreamSynchronize(stream_));

        float* boxes = (float*)buf_["dets"].host;   // (N,300,4) xywh
        float* logits = (float*)buf_["labels"].host; // (N,300,C)
        int N = buf_["dets"].bytes / (4 * sizeof(float)); // 300

        struct Cand { float x1, y1, x2, y2, score; int cls; };
        std::vector<Cand> cands;
        cands.reserve(N);

        for (int i = 0; i < N; ++i) {
            int best = -1; 
            float best_s = -1.f;
            for (int c = 0; c < num_cls_; ++c) {
                float sc = logits[i * num_cls_ + c];
                if (sc > best_s) { best_s = sc; best = c; }
            }
            if (best_s < (float)conf_) continue;

            float cx = boxes[4 * i + 0], cy = boxes[4 * i + 1];
            float w = boxes[4 * i + 2], h = boxes[4 * i + 3];
            cx *= input_wh_;
            cy *= input_wh_;
            w *= input_wh_;
            h *= input_wh_;
            float x1 = (cx - w / 2 - px) / s, y1 = (cy - h / 2 - py) / s;
            float x2 = (cx + w / 2 - px) / s, y2 = (cy + h / 2 - py) / s;

            cands.push_back({x1, y1, x2, y2, best_s, best});
        }

        // Greedy NMS (optionally class-agnostic)
        std::vector<int> order(cands.size());
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](int a, int b){ return cands[a].score > cands[b].score; });
        std::vector<int> keep;
        keep.reserve(order.size());
        for (int idx_a : order) {
            bool ok = true;
            for (int idx_b : keep) {
                if (!agnostic_nms_ && cands[idx_a].cls != cands[idx_b].cls) continue;
                float iou = iou_xyxy(cands[idx_a].x1, cands[idx_a].y1, cands[idx_a].x2, cands[idx_a].y2,
                                     cands[idx_b].x1, cands[idx_b].y1, cands[idx_b].x2, cands[idx_b].y2);
                if (iou > (float)overlap_) { ok = false; break; }
            }
            if (ok) keep.push_back(idx_a);
        }

        vision_msgs::msg::Detection2DArray arr; 
        arr.header = msg->header;
        cv::Mat anno = cv_ptr->image.clone();
        for (int k : keep) {
            const Cand& b = cands[k];
            vision_msgs::msg::Detection2D det;
            det.bbox.center.position.x = (b.x1 + b.x2) / 2.f;
            det.bbox.center.position.y = (b.y1 + b.y2) / 2.f;
            det.bbox.size_x = b.x2 - b.x1; 
            det.bbox.size_y = b.y2 - b.y1;

            vision_msgs::msg::ObjectHypothesisWithPose hpo;
            hpo.hypothesis.class_id = classes_[b.cls];
            hpo.hypothesis.score = b.score;
            det.results.push_back(hpo);
            arr.detections.push_back(det);

            cv::rectangle(anno, {(int)b.x1, (int)b.y1}, {(int)b.x2, (int)b.y2}, {0, 255, 0}, 2);
            cv::putText(anno, classes_[b.cls] + ":" + std::to_string(b.score).substr(0, 4),
                        {(int)b.x1, (int)(b.y1 - 4)}, cv::FONT_HERSHEY_SIMPLEX, 0.5, {0, 255, 0}, 1);
        }
        RCLCPP_INFO_THROTTLE(get_logger(), *get_clock(), 1000,
                             "detections: %zu (conf %.2f, iou %.2f)",
                             arr.detections.size(), conf_, overlap_);
        det_pub_->publish(arr);
        viz_pub_->publish(*cv_bridge::CvImage(msg->header, "bgr8", anno).toImageMsg());
    }
};

// ─── main ────────────────────────────────────────────────────────────────────
int main(int argc, char** argv) {
    rclcpp::init(argc, argv);
    rclcpp::spin(std::make_shared<RfDetrNode>());
    rclcpp::shutdown();
    return 0;
}
