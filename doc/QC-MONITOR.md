# Acquisition and mass accuracy monitoring

Use the full acquisition and the TSV report. No database or second tagging pass is needed.

```sh
FASTag -in run.raw -out tags.tsv -qc_out qc.tsv -qc_monitor -threads 3
```

With a known MS1 reference, add e.g. `-qc_ms1_ref 445.120025` only if this ion is expected. Set `-qc_ms2_ref` to an appropriate MS2 ion (default 147.112804, singly charged lysine y1). Zero disables that level. MS1 reference-ion monitoring is off by default because it can require decoding the m/z array. Reference settings apply only with `-qc_monitor`.

The optional `monitor` section follows the existing TSV rows. It requires a full run. For full mzQC monitoring omit `-out`. It does not modify spectra, tags or calibration. Compare like acquisition methods. No threshold here establishes a hardware fault.

## In the app

The Run QC workflow has the setting **Acquisition monitor** (`-qc_monitor`); the reference ions and the two drop settings are under Advanced, Run QC. The QC tab then shows an Acquisition monitor section: the run-level rows in words and the tag yield per minute as a chart with a table view. The app refuses the monitor together with subsampling, and does not send it with an `.mzQC` report. `-qc_dips_out` and `-qc_dip_refs` are command-line only.

## QC-only mode

```sh
FASTag -in run.raw -qc_out run.mzQC -threads 3
```

Without `-out`, FASTag generates tags in memory for counting and QC and skips tag row formatting. Use `-qc_out run.tsv` for a tabular report or `-qc_out run.mzQC` for a single mzQC document. Include `-out tags.tsv` to request the tag list and the usual QC report. The `tag_count` row counts generated tags before output-only subsumption. `ms2_tagged_e001` counts spectra with a qualifying tag.

The full monitor runs automatically. MS1 and MS2 reference masses default to 445.120025 and 147.112804 in this mode. Override them with `-qc_ms1_ref` and `-qc_ms2_ref` for the experiment or set either to zero to disable it. Only interpret errors for reference ions expected in the sample. The PSM estimate needs a supplied `-qc_psm_calibration` table. Method filtering requires `-qc_dip_refs`. Unavailable measurements remain n/a.

The standard PSI-MS metrics are accompanied by a FASTag-specific table, `FASTAG:0000001`. Its vocabulary is embedded as a data URI. Some readers may display only standard metrics. The five string columns `FASTAG:0000002` through `FASTAG:0000006` correspond to section, key, value, n and description. For example, read the run alert with Python.

```python
import json
with open("run.mzQC") as f:
    run = json.load(f)["mzQC"]["runQualities"][0]
table = next(m["value"] for m in run["qualityMetrics"] if m["accession"] == "FASTAG:0000001")
rows = dict(zip(table["FASTAG:0000003"], table["FASTAG:0000004"]))
print(rows["tag_count"], rows["tic_drop_alert"])
```

## Reading the rows

* `rt_120s_*` summarizes [120,180) seconds of retention time. The suffixes ms2, tagged, yield and mean_tic report counts, fraction tagged at E ≤ 0.01 and mean summed MS2 intensity. Only occupied minutes are emitted. An MS1-only minute has zero MS2 and undefined yield. Compare ms1_timed and ms2_timed to their denominators before interpreting coverage. ms2_tic_median uses all readable MS2 including untimed spectra.
* ms1_gap_p95_s, ms1_gap_max_s and ms1_gap_count use positive MS1 intervals. ms1_long_cycle_count counts intervals exceeding three times their median. A gap must additionally exceed five seconds. This operational threshold is provisional. Missing or decreasing MS1 times or fewer than five intervals suppress gap and dip calls.
* tic_dips_50, tic_dips_80 and tic_dips_90 count entries into each loss band relative to the median of nine prior baseline MS1 scans. The baseline freezes at 50% loss and resumes after recovery. Missing intensities and acquisition gaps reset the history. tic_loss_max and tic_loss_rt_s identify the deepest fractional loss and its time. Total, median and longest durations use completed 80% dips through the first scan below 80% loss. Censored events end at gaps or acquisition end and are counted separately. Planned gradient changes and a low baseline can produce many crossings. Treat these as review candidates.
* ms1_ref_ppm and ms2_ref_ppm use the median signed error (observed minus reference, divided by reference, times one million). The strongest positive peak within ±25 ppm contributes at most once per readable FTMS or TOF spectrum. Profile input uses a sampled apex, without a centroid fit; profile MS2 from mzPeak are the exception, since FASTag centroids them on reading (`-pick_profile`), so their MS2 TIC and ppm rows are not comparable with those of the same run as mzML. ref_hits reports candidate count and its n column reports readable eligible scans. ref_mad_ppm measures unscaled median absolute deviation. At least 20 matches are required for a run and 10 for each rt_*_ms1_ppm or rt_*_ms2_ppm window. n/a means insufficient evidence. No matching is attempted for drift beyond the window. An interfering ion can mimic a shift. Check reference identity, coverage, dispersion and trends before inferring miscalibration.

## Validation

Run CTest targets qc_monitor_test and run_qc_cli_test for injected errors, dropouts, gaps, unavailable data, thread consistency and unchanged legacy output. The QC4Life scratch harness in bench/qc_monitor.py compares four arms with the same compiler, OpenMS, thread count and files. A is the parent build, B enables monitoring, C also requests MS1 at 445.120025 and D uses the new build without monitoring. Timings include process startup, RAW read, tagging and report output. Hash checks and transfers are outside the timed interval.

## Filtered TIC events

```sh
FASTag -in run.raw -out tags.tsv -qc_out qc.tsv -qc_monitor \
  -qc_dips_out events.tsv -qc_dip_min_s 2 -qc_dip_trim_pct 5
```

The optional event file has one header and one line per retained event. The monitor summary includes the same event counts even without the file. The original tic_dips rows remain available as raw crossing counts. They use a different baseline and are not a denominator for estimating detector precision.

1. Restrict event detection to the central 90% of the MS1 time span by default. Change the percentage removed **at each end** with -qc_dip_trim_pct (0 to below 50). This is a proxy for gradient boundaries. It does not read a pump method.
2. Seed a rolling median with nine in-range MS1 scans. Smooth subsequent nine-scan medians exponentially using elapsed time and a five-second time constant. Freeze the reference during a candidate. Missing MS1 signal measurements and acquisition gaps reset the history.
3. Start at ≤20% of baseline. Require two scans at or below that threshold and a duration of at least -qc_dip_min_s seconds (default 2). End at the first of two consecutive scans at ≥50%. A gap, unreadable scan, boundary or run end before recovery censors the event at the last observed scan. Censored durations are lower bounds.
4. For each half-open interval [start_s,end_s), compare its tagged MS2 fraction with the preceding 60 seconds, shortened at the previous candidate end, interruption or analysis boundary. yield_loss is one minus the ratio of event to preceding yield. coincident_loss is 1 for at least 50% relative loss and 0 otherwise. Fewer than ten MS2 on either side or a zero reference yield gives n/a. No MS2 during a dip is unassessable for tag yield.
5. dip_tag_loss uses comparable events as its n. dip_observed_s includes the observed portions of censored events. dip_rejected counts short or single-low-scan candidates inside the analyzed region. The dip_events row is n/a for insufficient MS1 history. The detector describes changes in signal and does not infer a physical cause.

## Peer transitions and run alerts

```sh
FASTag -in target.raw -out tags.tsv -qc_monitor -qc_out qc.tsv \
  -qc_dips_out events.tsv -qc_dip_refs peer1.tsv peer2.tsv peer3.tsv
```

Supply one unedited event TSV per other acquisition on the same instrument, gradient, sample class and acquisition method. Include header-only files from evaluable runs with no events. Do not include the target, copies of one run, or unavailable MS1 measurements. Method identity is supplied by the operator. File names alone cannot establish equivalence. Without references all events remain visible and unsuppressed.

* **Method filter.** A sustained event (observed duration ≥120 s) needs a sustained event starting within ±30 s in at least two separate references and at least two thirds of all supplied runs. Each file has one vote. The TSV preserves every event with event_class, reference_support, reference_runs and suppressed. dip_alerts excludes shared transitions. The original dip counts, tag-loss totals and durations retain them for audit. Shared faults can recur too, so review shared transitions before treating them as planned.
* **Run alert.** `tic_drop_alert` is 1 for at least two retained drops or a single retained drop lasting at least 120 seconds, 0 otherwise, and n/a without an evaluable baseline. Spacing is irrelevant. A single short drop remains in the event file for review. The event count `dip_alerts` is distinct from this binary flag. A censored drop counts only for the time actually observed.
* **TIC source.** The monitor prefers each MS1 spectrum’s finite, nonnegative total ion current (MS:1000285 in mzML, total ion current metadata in mzPeak). Zero is a valid observation. If absent or invalid, use the sum of available peak intensities. The `ms1_tic_embedded` and `ms1_tic_recomputed` rows count timed scans by source. No MS1 trace means no drop call. Other QC statistics such as half-TIC still require peak data. This detector uses the combined trace, so review acquisition changes including FAIMS switching.
* **mzPeak input.** A monitored run reads the archive as a stream at every thread count, since reading by index returns MS1 spectra without peaks. Above eight threads this forgoes the faster by-index reader. MS1 peaks are held only when the archive states no usable TIC or an MS1 reference is set.
* **Scores.** dip_isolated_score_s sums duration weighted by maximum fractional loss for short events. dip_sustained_score_s sums observed sustained seconds. Both exclude suppressed transitions. The monitor no longer emits spray cycle or periodicity rows.

The thresholds are exploratory. Use independent same-method references collected before the target for prospective monitoring. In retrospective evaluations exclude the target from its own reference set.
