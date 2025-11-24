import argparse
import os
from rfdetr import RFDETRSmall, RFDETRMedium

def main():
    parser = argparse.ArgumentParser(description='Export RF-DETR model to ONNX')
    parser.add_argument('weights_path', type=str, help='Path to the weights file')
    parser.add_argument('dataset_path', type=str, help='Path to the dataset directory')
    
    args = parser.parse_args()
    
    # Set output directory to "output" under the dataset folder
    output_dir = os.path.join(args.dataset_path, "output")
    
    # Create output directory if it doesn't exist
    os.makedirs(output_dir, exist_ok=True)
    
    print("Exporting model to ONNX format...")
    model = RFDETRMedium(pretrain_weights=args.weights_path)
    model.export(output_dir=output_dir)

if __name__ == "__main__":
    main()