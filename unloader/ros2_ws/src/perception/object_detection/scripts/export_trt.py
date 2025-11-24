#!/usr/bin/env python3
"""
TensorRT Engine Export Script

This script converts ONNX models to TensorRT engines with the following performance optimizations enabled by default:
- memPoolSize=workspace:4096 (4096 MiB workspace)
"""
import os
import argparse
import tensorrt as trt


def main(
    onnx_path: str,
    engine_path: str,
    batch_size: int = 1,
    use_fp16: bool = False,
    verbose: bool = False,
) -> None:
    """Convert an ONNX model to a TensorRT engine compatible with TRT 10.x."""
    logger = trt.Logger(trt.Logger.VERBOSE if verbose else trt.Logger.INFO)

    builder = trt.Builder(logger)

    # Still required in TRT 10.x to get full dynamic shape support
    explicit_batch = 1 << int(trt.NetworkDefinitionCreationFlag.EXPLICIT_BATCH)
    network = builder.create_network(flags=explicit_batch)

    parser = trt.OnnxParser(network, logger)
    config = builder.create_builder_config()
    config.set_memory_pool_limit(trt.MemoryPoolType.WORKSPACE, 4096 << 20)  # 4096 MiB

    if use_fp16 and builder.platform_has_fast_fp16:
        config.set_flag(trt.BuilderFlag.FP16)

    if not os.path.isfile(onnx_path):
        raise FileNotFoundError(f"ONNX file not found: {onnx_path}")

    print(f"[INFO] Loading ONNX model from {onnx_path}")
    with open(onnx_path, "rb") as f:
        if not parser.parse(f.read()):
            for idx in range(parser.num_errors):
                print(parser.get_error(idx))
            raise RuntimeError("Failed to parse the ONNX file.")

    print("[INFO] Parsed inputs:")
    for i in range(network.num_inputs):
        inp = network.get_input(i)
        print(f"  Input {i}: {inp.name}, shape = {inp.shape}, dtype = {inp.dtype}")

    print("Network outputs:")
    for i in range(network.num_outputs):
        out_name = network.get_output(i).name
        out_shape = network.get_output(i).shape
        print(f"  {out_name}: {out_shape}")

    # Set fixed batch size for all inputs
    for i in range(network.num_inputs):
        inp = network.get_input(i)
        print (inp.name)

    print(f"[INFO] Building the TensorRT engine with batch size {batch_size}...")
    engine = builder.build_engine_with_config(network, config)
    if engine is None:
        raise RuntimeError("Engine build failed.")

    print(f"[INFO] Serialising engine to {engine_path}")
    with open(engine_path, "wb") as f:
        f.write(engine.serialize())
    print("[INFO] Engine export complete.")


if __name__ == "__main__":
    ap = argparse.ArgumentParser("Convert ONNX → TensorRT Engine")
    ap.add_argument("-i", "--onnx", required=True, help="Input ONNX file")
    ap.add_argument("-o", "--saveEngine", default="model.engine", help="Output plan file")
    ap.add_argument("-b", "--batchSize", type=int, default=1, help="Fixed batch size")
    ap.add_argument("--fp16", action="store_true", help="Enable FP16")
    ap.add_argument("--verbose", action="store_true", help="Verbose TRT logging")
    args = ap.parse_args()

    main(
        onnx_path=args.onnx,
        engine_path=args.saveEngine,
        batch_size=args.batchSize,
        use_fp16=args.fp16,
        verbose=args.verbose,
    )
