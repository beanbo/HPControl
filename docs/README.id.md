# HPControl

[English](../README.md) · [简体中文](README.zh-CN.md) · [हिन्दी](README.hi.md) · [Español](README.es.md) · [العربية](README.ar.md) · [Français](README.fr.md) · [বাংলা](README.bn.md) · [Português](README.pt.md) · **Bahasa Indonesia** · [اردو](README.ur.md) · [Русский](README.ru.md)

Pindai tumpukan dokumen bolak-balik dengan pengumpan satu sisi, buat PDF yang teksnya bisa dicari, lalu periksa sisa toner sebelum mencetak. HPControl adalah aplikasi independen untuk Windows 11 x64 yang mendukung printer dan pemindai HP yang kompatibel.

**[Unduh penginstal](https://github.com/beanbo/HPControl/releases/download/v1.1.0/HPControl-1.1.0-x64-Setup.exe)** · [EXE tanpa instalasi](https://github.com/beanbo/HPControl/releases/download/v1.1.0/HPControl-1.1.0-x64.exe) · [SHA256SUMS](https://github.com/beanbo/HPControl/releases/download/v1.1.0/SHA256SUMS) · [Semua rilis](https://github.com/beanbo/HPControl/releases/latest)

![Tampilan HPControl dengan contoh data toner, kertas, jumlah halaman, dan antrean cetak](../docs/images/hpcontrol-overview.png)

## Mulai menggunakan HPControl

1. Instal aplikasi untuk akun Windows Anda atau jalankan berkas EXE mandiri. Kedua berkas tidak memiliki tanda tangan digital. Sebelum menjalankannya, cocokkan hash SHA-256 berkas pilihan Anda dengan nilai di `SHA256SUMS`.
2. Tambahkan printer di Windows, lalu pilih di **Devices**. Jika printer jaringan tidak terdeteksi, coba **Connect by IP**. Pencetakan memerlukan driver Windows yang sesuai.
3. Buka **Scan → Scanner** untuk melihat pratinjau halaman atau mengimpor gambar. Simpan pekerjaan Anda sebelum keluar. Secara default, HPControl tetap berjalan di baki sistem saat jendela ditutup. Pilih **Quit** di menu ikon untuk keluar.

## Fitur

- **Pindai dua sisi** — Di **Scan → Two sides**, pindai semua sisi depan, balik tumpukan kertas, lalu pindai sisi belakang. Periksa pasangan pertama dan terakhir. Jika perlu, balik urutan sisi belakang atau putar 180°. Halaman bisa digabungkan setelah jumlah kedua sisi sama.
- **Dokumen yang bisa ditelusuri** — **Scan → OCR** menggunakan Windows OCR di komputer Anda untuk mengenali teks bahasa Inggris dan Rusia. Periksa nama berkas yang disarankan dan teks hasil pengenalan, lalu ekspor sebagai PDF yang bisa dicari, TXT, atau CSV. Periksa setiap sel tabel sebelum menggunakan datanya.
- **Salinan kartu identitas dan paspor** — **Scan → ID copy** menempatkan kedua sisi kartu atau dua pasang halaman paspor yang berhadapan pada satu lembar A4. Sesuaikan batas potongan dan periksa pratinjau sebelum menyimpan atau mencetak.
- **Hemat toner** — Tempel tangkapan layar berlatar gelap ke **Print & queue → Economy print**. Bandingkan versi yang lebih terang dengan gambar asli, lalu cetak atau simpan sebagai PNG. Persentase menunjukkan tingkat kegelapan rata-rata gambar.
- **Kontrol printer** — Lihat sisa toner, riwayat pemakaian, dan peringatan toner menipis. Ubah pengaturan cetak bawaan, jeda pekerjaan, atau batalkan pencetakan.

## Pintasan pindai cepat

Saat HPControl berjalan, tekan `Ctrl+Shift+S` di aplikasi apa pun untuk mulai memindai. Di **Preferences → Quick scan shortcut**, ketik kombinasi tombol atau pilih **Record** lalu tekan kombinasi yang diinginkan. Pilih **Apply** untuk menyimpan. **Esc** membatalkan perekaman. Nonaktifkan sakelar untuk tetap menyimpan pintasan. **Clear** menghapusnya dan **Reset** mengembalikan pintasan bawaan. Jika Windows menolak pintasan baru, pintasan lama tetap aktif.

![Kontrol untuk merekam, menerapkan, menghapus, dan mengatur ulang pintasan](../docs/images/hpcontrol-shortcut.png)

## Kompatibilitas dan data

Antarmuka tersedia dalam bahasa Inggris dan Rusia. OCR memerlukan komponen bahasa Windows yang sesuai. Deteksi perangkat dan pembacaan status diperiksa pada HP Color Laser MFP 179fnw. Alur pemindaian dan pencetakan diuji dengan simulasi pemindaian dan printer virtual. Dukungan eSCL, WIA, informasi bahan habis pakai, dan pemeliharaan bergantung pada model dan driver.

Pengaturan dan riwayat toner disimpan di `%LOCALAPPDATA%\HPControl`. Folder bawaan untuk hasil pemindaian adalah `Pictures\HPControl Scans`. Gunakan jaringan lokal tepercaya. Beberapa protokol printer menggunakan HTTP tanpa enkripsi. Pemeliharaan yang memerlukan kata sandi membutuhkan sertifikat HTTPS tepercaya. HPControl tidak berafiliasi dengan HP.

[Kompilasi dan pengujian](../BUILDING.md) · [Laporkan masalah](https://github.com/beanbo/HPControl/issues) · [Pemberitahuan pihak ketiga](../THIRD-PARTY-NOTICES.txt)
