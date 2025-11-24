import os
from roboflow import Roboflow

# Set up your variables here
API_KEY = "KZoWsAvtBGh8m9BEQCfw"
PROJECT_ID = "office-dish-detection-jlglu"

# Path to dataset directory
DATASET_DIR = "./images"

# Initialize the Roboflow object with your API key
rf = Roboflow(api_key=API_KEY)

# Get project handle
project = rf.workspace().project(PROJECT_ID)

# Gather image files (modify extensions as needed)
image_files = [f for f in os.listdir(DATASET_DIR) if f.lower().endswith(('.jpg', '.jpeg', '.png'))]
image_files.sort()  # If order is important

print(f"Found {len(image_files)} images in {DATASET_DIR}.")

SEQUENCE_SIZE = len(image_files)

# Upload images
for idx, filename in enumerate(image_files, 1):
    image_path = os.path.join(DATASET_DIR, filename)
    print(f"Uploading {image_path} ({idx}/{len(image_files)}) ...")
    try:
        response = project.upload(
            image_path=image_path,
            # batch_name=BATCH_NAME,
            # split=SPLIT,
            num_retry_uploads=3,
            # tag_names=TAGS,
            sequence_number=idx,
        )
        print("Upload result:", response)
    except Exception as e:
        print(f"Failed to upload {image_path}: {e}")
