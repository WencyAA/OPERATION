import argparse
import os
from rfdetr import RFDETRSmall

def main():
    parser = argparse.ArgumentParser(description='Train RF-DETR model')
    parser.add_argument('dataset_path', type=str, help='Path to the dataset directory')
    parser.add_argument('--epochs', type=int, default=10, help='Number of training epochs')
    parser.add_argument('--batch-size', type=int, default=4, help='Batch size for training')
    parser.add_argument('--grad-accum-steps', type=int, default=4, help='Gradient accumulation steps')
    parser.add_argument('--lr', type=float, default=1e-4, help='Learning rate')
    parser.add_argument('--resume', type=str, help='Path to checkpoint file to resume training from')
    parser.add_argument('--early-stopping', action='store_true', default=False, help='Enable early stopping')
    parser.add_argument('--save-onnx', action='store_true', default=True, help='Save model in ONNX format (default: True)')
    parser.add_argument('--no-save-onnx', action='store_false', dest='save_onnx', help='Disable saving ONNX format')
    
    args = parser.parse_args()
    
    # Set output directory to "output" under the dataset folder
    output_dir = os.path.join(args.dataset_path, "output")
    
    # Create output directory if it doesn't exist
    os.makedirs(output_dir, exist_ok=True)
    
    model = RFDETRSmall()
    
    # Prepare training arguments
    train_args = {
        'dataset_dir': args.dataset_path,
        'epochs': args.epochs,
        'batch_size': args.batch_size,
        'grad_accum_steps': args.grad_accum_steps,
        'lr': args.lr,
        'output_dir': output_dir,
        'early_stopping': args.early_stopping
    }
    
    # Only add resume if provided
    if args.resume:
        train_args['resume'] = args.resume
    
    model.train(**train_args)

    print ("Training complete")
    
    # Export to ONNX if enabled
    if args.save_onnx:
        print("Exporting model to ONNX format...")
        model = RFDETRSmall(pretrain_weights=output_dir + "/checkpoint.pth")
        model.export(output_dir=output_dir)

if __name__ == "__main__":
    main()