/* Small settings. Secrets are encrypted with a key that stays in the phone's keystore. SPDX-License-Identifier: MIT */
package me.topflow.manager;

import android.content.Context;
import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.security.KeyStore;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

final class Vault {
    private static final String STORE = "AndroidKeyStore", NAME = "topflow";
    private final SharedPreferences p;

    Vault(Context c) { p = c.getSharedPreferences("topflow", Context.MODE_PRIVATE); }

    private static SecretKey key() throws Exception {
        KeyStore s = KeyStore.getInstance(STORE);
        s.load(null);
        if (s.containsAlias(NAME)) return (SecretKey) s.getKey(NAME, null);
        KeyGenerator g = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, STORE);
        g.init(new KeyGenParameterSpec.Builder(NAME, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build());
        return g.generateKey();
    }

    synchronized void put(String k, String v, boolean secret) {
        if (v.length() == 0) { p.edit().remove(k).apply(); return; }
        if (!secret) { p.edit().putString(k, v).apply(); return; }
        try {
            Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
            c.init(Cipher.ENCRYPT_MODE, key());
            c.updateAAD(k.getBytes("UTF-8"));
            byte[] e = c.doFinal(v.getBytes("UTF-8"));
            p.edit().putString(k, Base64.encodeToString(c.getIV(), Base64.NO_WRAP) + ":" + Base64.encodeToString(e, Base64.NO_WRAP)).apply();
        } catch (Exception e) {
            p.edit().remove(k).apply();              /* a phone without a working keystore: just don't remember it */
        }
    }

    synchronized String get(String k, boolean secret) {
        String v = p.getString(k, "");
        if (!secret || v.length() == 0) return v;
        try {
            String[] s = v.split(":");
            Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
            c.init(Cipher.DECRYPT_MODE, key(), new GCMParameterSpec(128, Base64.decode(s[0], Base64.NO_WRAP)));
            c.updateAAD(k.getBytes("UTF-8"));
            return new String(c.doFinal(Base64.decode(s[1], Base64.NO_WRAP)), "UTF-8");
        } catch (Exception e) {
            return "";
        }
    }
}
