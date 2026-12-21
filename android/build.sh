#!/bin/bash
# Builds the tablet APK without Gradle: aapt -> javac -> dx (dalvik-exchange) -> zipalign -> apksigner.
# Needs (Debian/Ubuntu): aapt dalvik-exchange zipalign apksigner openjdk-17-jdk-headless,
# plus third_party/android-34/android.jar (see third_party/README.md).
set -euo pipefail
cd "$(dirname "$0")"
JAR=$(cd ..; pwd)/third_party/android-34/android.jar
OUT=build
rm -rf $OUT && mkdir -p $OUT/gen $OUT/classes assets/fonts
cp ../fonts/*.ttf assets/fonts/

aapt package -f -m -J $OUT/gen -M AndroidManifest.xml -S res -A assets -I $JAR -F $OUT/res.apk
javac -nowarn -Xlint:none -source 8 -target 8 -encoding UTF-8 -bootclasspath $JAR -d $OUT/classes \
  $(find src -name '*.java') $(find $OUT/gen -name '*.java') 2>&1 | grep -v "warning: \[options\]" || true
test -f $OUT/classes/app/slate/MainActivity.class
dalvik-exchange --dex --min-sdk-version=26 --output=$OUT/classes.dex $OUT/classes
cp $OUT/res.apk $OUT/unaligned.apk
(cd $OUT && aapt add -f unaligned.apk classes.dex >/dev/null)
zipalign -f -p 4 $OUT/unaligned.apk $OUT/aligned.apk
# Signing. Official builds use the release key, which is never in the repository:
#   SLATE_KEYSTORE=/path/to/release.keystore SLATE_KEY_PASS=... ./build.sh
# Without it, a throwaway key is made so you can build and install your own copy.
KS=${SLATE_KEYSTORE:-debug.keystore}
PASS=${SLATE_KEY_PASS:-android}
ALIAS=${SLATE_KEY_ALIAS:-slate}
if [ ! -f "$KS" ]; then
  keytool -genkeypair -keystore "$KS" -storepass "$PASS" -keypass "$PASS" \
    -alias "$ALIAS" -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Slate local build" >/dev/null 2>&1
fi
apksigner sign --ks "$KS" --ks-pass pass:"$PASS" --key-pass pass:"$PASS" --ks-key-alias "$ALIAS" \
  --out $OUT/Slate.apk $OUT/aligned.apk
apksigner verify $OUT/Slate.apk
ls -la $OUT/Slate.apk
