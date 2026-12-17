//! The Dolby Vision metadata step of the converter (libsbdts): one RPU (an HEVC UNSPEC62 NAL unit, its two-byte
//! header and emulation prevention included, as it stands in the stream) rewritten for a single-layer profile 8.1
//! stream, through libdovi's own conversion (mode 2: the enhancement layer's part dropped, the base layer's mapping
//! kept, the display metadata untouched). Optionally append neutral CMv4.0 metadata to legacy display metadata.
//! Nothing is decoded or kept between calls.
use dolby_vision::rpu::dovi_rpu::DoviRpu;

/// The RPU in `src` for profile 8.1, written to `dst`. Its size, or -1: not an RPU, not one of profile 7 or 8 (5 and
/// the others never pass for an HDR10 base), or larger than `cap`.
///
/// # Safety
/// `src` and `dst` point to `len` and `cap` bytes that don't overlap.
#[no_mangle]
pub unsafe extern "C" fn sbdovi_to81(src: *const u8, len: usize, dst: *mut u8, cap: usize) -> isize {
    if src.is_null() || dst.is_null() || len < 3 || len > 64 * 1024 {
        return -1;
    }
    let out = (|| {
        let mut rpu = DoviRpu::parse_unspec62_nalu(std::slice::from_raw_parts(src, len)).ok()?;
        if rpu.dovi_profile != 7 && rpu.dovi_profile != 8 {
            return None;
        }
        rpu.convert_with_mode(2).ok()?;
        rpu.write_hevc_unspec62_nalu().ok()
    })();
    match out {
        Some(b) if b.len() <= cap => {
            std::ptr::copy_nonoverlapping(b.as_ptr(), dst, b.len());
            b.len() as isize
        }
        _ => -1,
    }
}


use dolby_vision::rpu::extension_metadata::{
    blocks::{ExtMetadataBlock, ExtMetadataBlockLevel3, ExtMetadataBlockLevel9,
             ExtMetadataBlockLevel11},
    CmV40DmData, DmData, WithExtMetadataBlocks,
};

// Equivalent to libdovi 3.4's add_cmv40_safe_default_metadata, used by
// pannal. Construct the blocks with the existing pinned libdovi 3.3.2 API.
// Do not replace authored CMv4, translate L2 into L8, or modify CMv2.9.
fn append_safe(rpu: &mut DoviRpu) -> Option<bool> {
    let Some(dm) = rpu.vdr_dm_data.as_mut() else { return Some(false); };
    if dm.cmv40_metadata.is_some() {
        return Some(false);
    }
    let mut ext = CmV40DmData::new_with_l254_402();
    ext.add_block(ExtMetadataBlock::Level3(ExtMetadataBlockLevel3::default())).ok()?;
    ext.add_block(ExtMetadataBlock::Level9(ExtMetadataBlockLevel9::default_dci_p3())).ok()?;
    ext.add_block(ExtMetadataBlock::Level11(ExtMetadataBlockLevel11 {
        content_type: 1, whitepoint: 0, reference_mode_flag: false,
        reserved_byte2: 0, reserved_byte3: 0,
    })).ok()?;
    dm.cmv40_metadata = Some(DmData::V40(ext));
    rpu.modified = true;
    Some(true)
}

/// Optional CMv4.0 append, with Profile 7 -> 8.1 conversion when requested.
/// >0: written NAL length; 0: original NAL is unchanged; -1: failure.
/// policy: 0 force, 1 first RPU, 2 already appending. Status: 1 appended, 0 unchanged,
/// 2 L2, 3 native CMv4, 4 unverified first RPU, -1 failure.
/// The input RPU is not modified. Profile 5/8 are never profile-converted.
/// # Safety
/// src, dst and status point to valid disjoint buffers of len, cap and int.
#[no_mangle]
pub unsafe extern "C" fn sbdovi_cmv40(src: *const u8, len: usize, dst: *mut u8,
                                      cap: usize, to81: i32, policy: i32, status: *mut i32) -> isize {
    if status.is_null() { return -1; }
    *status = -1;
    if src.is_null() || dst.is_null() || len < 3 || len > 64 * 1024 { return -1; }
    let result = (|| {
        let mut rpu = DoviRpu::parse_unspec62_nalu(std::slice::from_raw_parts(src, len)).ok()?;
        if to81 != 0 {
            if rpu.dovi_profile != 7 && rpu.dovi_profile != 8 { return None; }
            rpu.convert_with_mode(2).ok()?;
        } else if rpu.dovi_profile != 5 && rpu.dovi_profile != 8 {
            return None;
        }
        // Policy 0 = force; 1 = first RPU; 2 = already appending.
        // Check authored metadata before adding anything. Any L2 block, even neutral, is protected.
        let bypass = if policy != 0 {
            match rpu.vdr_dm_data.as_ref() {
                Some(dm) if dm.cmv40_metadata.is_some() => 3,
                Some(dm) if dm.get_block(2).is_some() => 2,
                None if policy == 1 => 4,
                _ => 0,
            }
        } else { 0 };
        let added = bypass == 0 && append_safe(&mut rpu)?;
        let status = if bypass != 0 { bypass } else if added { 1 } else { 0 };
        if !added && to81 == 0 { return Some((None, status)); }
        Some((Some(rpu.write_hevc_unspec62_nalu().ok()?), status))
    })();
    match result {
        Some((None, decision)) => { *status = decision; 0 }
        Some((Some(b), decision)) if b.len() <= cap => {
            std::ptr::copy_nonoverlapping(b.as_ptr(), dst, b.len());
            *status = decision;
            b.len() as isize
        }
        _ => -1,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    const FEL: &[u8] = include_bytes!("../../../tests/dovi/fel_orig.bin");
    const MEL: &[u8] = include_bytes!("../../../tests/dovi/mel_orig.bin");

    fn conv(nal: &[u8], cap: usize) -> isize {
        let mut out = vec![0u8; cap.max(1)];
        unsafe { sbdovi_to81(nal.as_ptr(), nal.len(), out.as_mut_ptr(), cap) }
    }

    #[test]
    fn profile7_becomes_81() {
        for raw in [FEL, MEL] {
            let src = DoviRpu::parse_unspec62_nalu(raw).unwrap();
            assert_eq!(src.dovi_profile, 7);
            let nal = src.write_hevc_unspec62_nalu().unwrap();
            let mut out = vec![0u8; 8192];
            let n = unsafe { sbdovi_to81(nal.as_ptr(), nal.len(), out.as_mut_ptr(), out.len()) };
            assert!(n > 0);
            let got = DoviRpu::parse_unspec62_nalu(&out[..n as usize]).unwrap();
            assert_eq!(got.dovi_profile, 8);
            assert!(got.el_type.is_none());
            assert!(got.header.disable_residual_flag);
            assert_eq!(format!("{:?}", got.vdr_dm_data), format!("{:?}", src.vdr_dm_data));
            if let Ok(dir) = std::env::var("SBDOVI_SAMPLES") {
                let name = if raw.len() == FEL.len() { "fel" } else { "mel" };
                std::fs::write(format!("{dir}/{name}-in.nal"), &nal).unwrap();
                std::fs::write(format!("{dir}/{name}-out.nal"), &out[..n as usize]).unwrap();
            }
        }
    }

    const P5: &[u8] = include_bytes!("../../../tests/dovi/p5_orig.bin");
    const P8: &[u8] = include_bytes!("../../../tests/dovi/p8_orig.bin");
    const CM40: &[u8] = include_bytes!("../../../tests/dovi/cmv40_orig.bin");

    fn legacy(raw: &[u8]) -> (DoviRpu, Vec<u8>) {
        let mut rpu = DoviRpu::parse_unspec62_nalu(raw).unwrap();
        rpu.vdr_dm_data.as_mut().unwrap().cmv40_metadata = None;
        rpu.modified = true;
        let nal = rpu.write_hevc_unspec62_nalu().unwrap();
        (DoviRpu::parse_unspec62_nalu(&nal).unwrap(), nal)
    }

    fn append(nal: &[u8], to81: bool, cap: usize) -> (isize, i32, Vec<u8>) {
        let mut out = vec![0u8; cap.max(1)];
        let mut status = -99;
        let n = unsafe { sbdovi_cmv40(nal.as_ptr(), nal.len(), out.as_mut_ptr(),
            cap, if to81 { 1 } else { 0 }, 0, &mut status) };
        out.truncate(n.max(0) as usize);
        (n, status, out)
    }

    #[test]
    fn safe_append_keeps_original_dm_and_mapping() {
        for (raw, profile) in [(P5, 5), (P8, 8), (MEL, 7), (FEL, 7)] {
            let (mut old, nal) = legacy(raw);
            assert_eq!(old.dovi_profile, profile);
            let (n, status, out) = append(&nal, profile == 7, 8192);
            assert!(n > 0);
            assert_eq!(status, 1);
            let mut new = DoviRpu::parse_unspec62_nalu(&out).unwrap();
            assert_eq!(new.dovi_profile, if profile == 7 { 8 } else { profile });
            if profile == 7 { old.convert_with_mode(2).unwrap(); }
            let new_dm = new.vdr_dm_data.as_mut().unwrap();
            let Some(DmData::V40(ext)) = new_dm.cmv40_metadata.take() else { panic!("missing CMv4"); };
            let blocks = ext.blocks_ref();
            assert_eq!(blocks.iter().map(|b| b.level()).collect::<Vec<_>>(), vec![3, 9, 11, 254]);
            for block in blocks {
                match block {
                    ExtMetadataBlock::Level3(b) => assert_eq!((b.min_pq_offset, b.max_pq_offset, b.avg_pq_offset), (2048, 2048, 2048)),
                    ExtMetadataBlock::Level9(b) => assert_eq!(format!("{:?}", b), format!("{:?}", ExtMetadataBlockLevel9::default_dci_p3())),
                    ExtMetadataBlock::Level11(b) => assert_eq!((b.content_type, b.whitepoint, b.reference_mode_flag, b.reserved_byte2, b.reserved_byte3), (1, 0, false, 0, 0)),
                    ExtMetadataBlock::Level254(b) => assert_eq!((b.dm_mode, b.dm_version_index), (0, 2)),
                    _ => panic!("unexpected block"),
                }
            }
            assert_eq!(format!("{:?}", new.vdr_dm_data), format!("{:?}", old.vdr_dm_data));
            assert_eq!(format!("{:?}", new.rpu_data_mapping), format!("{:?}", old.rpu_data_mapping));
            if profile == 7 { assert!(new.header.disable_residual_flag); }
            // An already-appended RPU becomes an exact pass-through.
            assert_eq!(append(&out, false, 8192).0, 0);
        }
    }

    #[test]
    fn native_extension_is_never_replaced() {
        let original = DoviRpu::parse_unspec62_nalu(CM40).unwrap();
        assert!(original.vdr_dm_data.as_ref().unwrap().cmv40_metadata.is_some());
        let nal = original.write_hevc_unspec62_nalu().unwrap();
        let (n, status, _) = append(&nal, false, 8192);
        if original.dovi_profile == 5 || original.dovi_profile == 8 {
            assert_eq!((n, status), (0, 0));
        } else {
            assert_eq!((n, status), (-1, -1));
        }
        // Test genuine authored extension data on both single-layer profiles.
        for raw in [P5, P8] {
            let mut native = DoviRpu::parse_unspec62_nalu(raw).unwrap();
            native.vdr_dm_data.as_mut().unwrap().cmv40_metadata =
                original.vdr_dm_data.as_ref().unwrap().cmv40_metadata.clone();
            native.modified = true;
            let nal = native.write_hevc_unspec62_nalu().unwrap();
            let (n, status, _) = append(&nal, false, 8192);
            assert_eq!((n, status), (0, 0));
        }
        // Native authored P7 still needs the existing profile conversion but not new metadata.
        let mut p7 = DoviRpu::parse_unspec62_nalu(FEL).unwrap();
        p7.vdr_dm_data.as_mut().unwrap().cmv40_metadata =
            original.vdr_dm_data.as_ref().unwrap().cmv40_metadata.clone();
        p7.modified = true;
        let nal = p7.write_hevc_unspec62_nalu().unwrap();
        let (n, status, out) = append(&nal, true, 8192);
        assert!(n > 0);
        assert_eq!(status, 0);
        let new = DoviRpu::parse_unspec62_nalu(&out).unwrap();
        assert_eq!(format!("{:?}", new.vdr_dm_data), format!("{:?}", p7.vdr_dm_data));
    }

    #[test]
    fn auto_protects_authored_l2_and_native_metadata() {
        use dolby_vision::rpu::extension_metadata::blocks::ExtMetadataBlockLevel2;
        for (raw, p7) in [(P5, false), (P8, false), (FEL, true)] {
            let (mut rpu, _) = legacy(raw);
            rpu.vdr_dm_data.as_mut().unwrap().remove_metadata_level(2);
            rpu.modified = true;
            let clean = rpu.write_hevc_unspec62_nalu().unwrap();
            let run = |nal: &[u8], mode: i32| {
                let mut out = vec![0u8; 8192];
                let mut status = -99;
                let n = unsafe { sbdovi_cmv40(nal.as_ptr(), nal.len(), out.as_mut_ptr(),
                    out.len(), p7 as i32, mode, &mut status) };
                out.truncate(n.max(0) as usize);
                (n, status, out)
            };
            assert_eq!(run(&clean, 1).1, 1);
            rpu.vdr_dm_data.as_mut().unwrap().add_metadata_block(
                ExtMetadataBlock::Level2(ExtMetadataBlockLevel2::from_nits(100))).unwrap();
            let authored = rpu.write_hevc_unspec62_nalu().unwrap();
            for mode in [1, 2] {
                let (n, status, out) = run(&authored, mode);
                assert_eq!(status, 2);
                if p7 {
                    assert!(n > 0);
                    let got = DoviRpu::parse_unspec62_nalu(&out).unwrap();
                    assert_eq!(got.dovi_profile, 8);
                    assert_eq!(format!("{:?}", got.vdr_dm_data), format!("{:?}", rpu.vdr_dm_data));
                } else { assert_eq!(n, 0); }
            }
            assert_eq!(run(&authored, 0).1, 1);
            let (_, _, native) = run(&authored, 0);
            if !p7 { assert_eq!(run(&native, 1).1, 3); }
        }
    }

    #[test]
    fn append_failure_leaves_original_available() {
        let (_, nal) = legacy(P5);
        assert_eq!((append(&nal, false, 4).0, append(&nal, false, 4).1), (-1, -1));
        assert_eq!(append(&[0x7c, 1, 0x19, 0], false, 8192).0, -1);
        assert_eq!(append(&nal, true, 8192).0, -1); // P5 cannot become P8 via mode 2 here
        assert_eq!(append(&legacy(FEL).1, false, 8192).0, -1); // no unconverted P7
    }

    #[test]
    fn bad_input_fails() {
        let nal = DoviRpu::parse_unspec62_nalu(MEL).unwrap().write_hevc_unspec62_nalu().unwrap();
        assert_eq!(conv(&nal, 4), -1);
        assert_eq!(conv(&[0x7c, 1, 0x19, 0, 0, 0, 0, 0], 8192), -1);
        let mut out = [0u8; 16];
        assert_eq!(unsafe { sbdovi_to81(std::ptr::null(), 20, out.as_mut_ptr(), 16) }, -1);
    }
}
