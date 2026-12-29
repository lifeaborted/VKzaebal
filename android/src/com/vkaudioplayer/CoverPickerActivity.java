package com.vkaudioplayer;

import android.app.Activity;
import android.content.ClipData;
import android.content.Intent;
import android.graphics.Bitmap;
import android.net.Uri;
import android.os.Bundle;
import android.os.Parcelable;
import android.provider.MediaStore;
import android.util.Log;

import androidx.core.content.FileProvider;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.ArrayList;

public class CoverPickerActivity extends Activity {
    private static final String TAG = "VKAudioPlayer_CoverPick";
    private static final int REQ_PICK_COVER = 4102;
    private static final String CAPTURE_FILENAME = "cover_camera_capture.jpg";
    private static final String PICKED_FILENAME = "cover_picked_input.img";

    public static native void onNativeCoverPicked(String localFilePath);

    private File mCaptureFile = null;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        mCaptureFile = new File(getCacheDir(), CAPTURE_FILENAME);

        if (savedInstanceState != null) {
            return;
        }

        if (mCaptureFile.exists()) {
            //noinspection ResultOfMethodCallIgnored
            mCaptureFile.delete();
        }

        Intent galleryIntent = new Intent(Intent.ACTION_PICK, MediaStore.Images.Media.EXTERNAL_CONTENT_URI);
        galleryIntent.setType("image/*");

        ArrayList<Intent> extraIntents = new ArrayList<>();

        try {
            Uri cameraUri = FileProvider.getUriForFile(
                this,
                getPackageName() + ".fileprovider",
                mCaptureFile
            );
            Intent captureIntent = new Intent(MediaStore.ACTION_IMAGE_CAPTURE);
            captureIntent.putExtra(MediaStore.EXTRA_OUTPUT, cameraUri);
            captureIntent.setClipData(ClipData.newRawUri("", cameraUri));
            captureIntent.addFlags(Intent.FLAG_GRANT_WRITE_URI_PERMISSION | Intent.FLAG_GRANT_READ_URI_PERMISSION);
            extraIntents.add(captureIntent);
        } catch (Throwable t) {
            Log.w(TAG, "Unable to attach camera capture intent", t);
        }

        Intent filesIntent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        filesIntent.addCategory(Intent.CATEGORY_OPENABLE);
        filesIntent.setType("image/*");
        extraIntents.add(filesIntent);

        Intent chooser = Intent.createChooser(galleryIntent, "Выберите обложку");
        chooser.putExtra(Intent.EXTRA_INITIAL_INTENTS, extraIntents.toArray(new Parcelable[0]));

        try {
            startActivityForResult(chooser, REQ_PICK_COVER);
        } catch (Throwable t) {
            Log.e(TAG, "Failed to launch cover chooser", t);
            finish();
        }
    }

    @Override
    @SuppressWarnings("deprecation")
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);

        if (requestCode == REQ_PICK_COVER && resultCode == Activity.RESULT_OK) {
            String resolvedPath = null;
            File outFile = new File(getCacheDir(), PICKED_FILENAME);

            if (data != null && data.getData() != null) {
                Uri uri = data.getData();
                if (copyUriToFile(uri, outFile)) {
                    resolvedPath = outFile.getAbsolutePath();
                }
            } else if (data != null && data.getExtras() != null) {
                Object raw = data.getExtras().get("data");
                if (raw instanceof Bitmap) {
                    if (saveBitmapToFile((Bitmap) raw, outFile)) {
                        resolvedPath = outFile.getAbsolutePath();
                    }
                }
            } else if (mCaptureFile != null && mCaptureFile.exists() && mCaptureFile.length() > 0) {
                resolvedPath = mCaptureFile.getAbsolutePath();
            }

            if (resolvedPath != null && !resolvedPath.isEmpty()) {
                try {
                    onNativeCoverPicked(resolvedPath);
                } catch (Throwable t) {
                    Log.e(TAG, "Error delivering picked cover to native code", t);
                }
            }
        }

        finish();
    }

    private boolean copyUriToFile(Uri uri, File dest) {
        try (InputStream in = getContentResolver().openInputStream(uri);
             FileOutputStream out = new FileOutputStream(dest, false)) {
            if (in == null) {
                return false;
            }
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) >= 0) {
                out.write(buf, 0, n);
            }
            out.flush();
            return dest.exists() && dest.length() > 0;
        } catch (Throwable t) {
            Log.e(TAG, "Failed to copy picked URI to cache file", t);
            return false;
        }
    }

    private boolean saveBitmapToFile(Bitmap bmp, File dest) {
        try (FileOutputStream out = new FileOutputStream(dest, false)) {
            boolean ok = bmp.compress(Bitmap.CompressFormat.PNG, 95, out);
            out.flush();
            return ok && dest.exists() && dest.length() > 0;
        } catch (Throwable t) {
            Log.e(TAG, "Failed to save camera thumbnail bitmap", t);
            return false;
        }
    }
}
