$! VUPDATE_NIGHTLY.COM - check the VSI Service Platform every night (never installs)
$!
$!   @VUPDATE$ROOT:[COM]VUPDATE_NIGHTLY START [time]   queue it (default 02:00 daily)
$!   @VUPDATE$ROOT:[COM]VUPDATE_NIGHTLY STOP [ALL]     remove the queued job (ALL: every
$!                                                     user's, as PRODUCT REMOVE does)
$!   @VUPDATE$ROOT:[COM]VUPDATE_NIGHTLY NOW            run a check now, interactively
$! The batch job runs this with P1 = RUN: it queues tomorrow's run first, then runs
$! VUPDATE CHECK under the submitting user (who did VUPDATE LOGIN on this node).
$!
$! What is submitted is [DATA]VUPDATE_NIGHTLY_JOB.COM, which only calls this procedure by
$! name. The queue manager opens a job's procedure by file ID, and an upgrade replaces
$! this file: a job queued on it directly fails at its next run (NOTES N29). The job
$! file is made once, is not part of the kit, and must never be rewritten.
$!
$! When the findings differ from the last run (new updates, patches, security fixes,
$! or an error) it sends an operator message (REQUEST, to CENTRAL) and, when the
$! logical VUPDATE$NOTIFY_MAIL names a mail address, mails the report there.
$! Files, in VUPDATE$ROOT:[DATA]: NIGHTLY.LIS (the last report), NIGHTLY_FINDINGS.LIS
$! (what is compared), NIGHTLY_FAILURE.LIS (the last failed check's messages, kept until
$! the next failure), VUPDATE_NIGHTLY.LOG (the batch log).
$! Logicals: VUPDATE$NIGHTLY_TIME (hh:mm), VUPDATE$NIGHTLY_QUEUE (default SYS$BATCH).
$!
$ set noon
$ mode = f$edit(p1, "UPCASE,TRIM")
$ if mode .eqs. "" then mode = "NOW"
$ all = 0
$ if mode .eqs. "STOP" .and. f$edit(p2, "UPCASE,TRIM") .eqs. "ALL" then all = 1
$ jobname = "VUPDATE_NIGHTLY"
$ queue = f$trnlnm("VUPDATE$NIGHTLY_QUEUE")
$ if queue .eqs. "" then queue = "SYS$BATCH"
$ at = p2
$ if at .eqs. "" then at = f$trnlnm("VUPDATE$NIGHTLY_TIME")
$ if at .eqs. "" then at = "02:00"
$ data = "VUPDATE$ROOT:[DATA]"
$ jobfile = data + "VUPDATE_NIGHTLY_JOB.COM"
$ if mode .eqs. "START" then goto start
$ if mode .eqs. "STOP" then goto stop
$ if mode .eqs. "RUN" then goto run
$ if mode .eqs. "NOW" then goto check
$ write sys$error "VUPDATE_NIGHTLY: P1 must be START, STOP, NOW or RUN"
$ exit 44
$!
$ start:
$ gosub remove_jobs
$ after = f$cvtime("TOMORROW+" + at, "ABSOLUTE")
$ if f$cvtime(at) .gts. f$cvtime() then after = f$cvtime(at, "ABSOLUTE")
$ gosub submit
$ if .not. ok then exit 44
$ write sys$output "VUPDATE_NIGHTLY: queued on ''queue' for ''after', then daily at ''at'"
$ exit 1
$!
$ stop:
$ gosub remove_jobs
$ write sys$output "VUPDATE_NIGHTLY: ''removed' queued job(s) removed"
$ exit 1
$!
$ run:
$! Tomorrow's run first, so one failed check doesn't end the series.
$ gosub remove_jobs
$ after = f$cvtime("TOMORROW+" + at, "ABSOLUTE")
$ gosub submit
$ check:
$ set command VUPDATE$ROOT:[COM]VUPDATE.CLD
$ if f$search("''data'NIGHTLY_MSG.LIS") .nes. "" then delete/nolog 'data'NIGHTLY_MSG.LIS;*
$ define/user sys$output 'data'NIGHTLY_MSG.LIS
$ define/user sys$error 'data'NIGHTLY_MSG.LIS
$ vupdate check/output='data'NIGHTLY.LIS
$ st = $status
$ sev = st .and. 7
$ bad = sev .eq. 0 .or. sev .eq. 2 .or. sev .eq. 4  ! warning, error, fatal
$! The findings: report lines minus the two header lines (date, cache age), and the
$! message when the check failed.
$ open/write f 'data'NIGHTLY_NEW.LIS
$ nupd = 0
$ nsec = 0
$ nlic = 0
$ inlic = 0
$ if f$search("''data'NIGHTLY.LIS") .eqs. "" .or. bad then goto failed
$ open/read r 'data'NIGHTLY.LIS
$ rloop:
$ read/end=rdone r line
$ if f$locate("VUPDATE CHECK on", line) .eq. 0 then goto rloop
$ if f$locate("VSI catalogue:", line) .eq. 0 then goto rloop
$ if f$locate("/ALL also lists", line) .lt. f$length(line) then goto rloop
$! Excluded findings come last and don't count as changes (D29).
$ if f$locate("Excluded on this node", line) .eq. 0 then goto rdone
$ write f line
$! The licence sections (D31) come after the kits: their lines are counted apart.
$ if f$locate("Licence", line) .eq. 0 then inlic = 1
$ if f$extract(0, 2, line) .eqs. "  " .and. inlic then nlic = nlic + 1
$ if f$extract(0, 2, line) .eqs. "  " .and. .not. inlic then nupd = nupd + 1
$ if f$locate("security", line) .lt. f$length(line) then nsec = nsec + 1
$ goto rloop
$ rdone:
$ close r
$ goto compare
$ failed:
$! Every message line goes to the batch log and NIGHTLY_FAILURE.LIS; only the first is
$! compared, as the rest may differ from night to night. SYS$OUTPUT and SYS$ERROR
$! may have made a version each.
$ bad = 1
$ first = ""
$ open/write k 'data'NIGHTLY_FAILURE.LIS
$ write k "VUPDATE CHECK failed, ", f$time(), ", status ", f$fao("%X!XL", st)
$ write sys$output "VUPDATE CHECK failed, status ", f$fao("%X!XL", st)
$ vloop:
$ msgfile = f$search("''data'NIGHTLY_MSG.LIS;*", 1)
$ if msgfile .eqs. "" then goto vdone
$ open/read/error=vloop r 'msgfile'
$ floop:
$ read/end=fdone/error=fdone r line
$ if first .eqs. "" then first = line
$ write k line
$ write sys$output line
$ goto floop
$ fdone:
$ close r
$ goto vloop
$ vdone:
$ close k
$ purge/nolog 'data'NIGHTLY_FAILURE.LIS
$ if first .eqs. "" then first = "VUPDATE CHECK failed, status " + f$fao("%X!XL", st)
$ write f first
$ compare:
$ close f
$ checksum 'data'NIGHTLY_NEW.LIS
$ new = checksum$checksum
$ old = ""
$ if f$search("''data'NIGHTLY_FINDINGS.LIS") .nes. ""
$ then
$   checksum 'data'NIGHTLY_FINDINGS.LIS
$   old = checksum$checksum
$ endif
$ rename/nolog 'data'NIGHTLY_NEW.LIS 'data'NIGHTLY_FINDINGS.LIS
$ purge/nolog 'data'NIGHTLY_FINDINGS.LIS
$ if f$search("''data'NIGHTLY_MSG.LIS") .nes. "" then delete/nolog 'data'NIGHTLY_MSG.LIS;*
$ if f$search("''data'NIGHTLY.LIS;-1") .nes. "" then purge/nolog 'data'NIGHTLY.LIS
$ node = f$edit(f$getsyi("SCSNODE"), "TRIM")
$ if bad
$ then
$   text = "VUPDATE on ''node': the nightly check failed, see ''data'NIGHTLY_FAILURE.LIS"
$ else
$   if nupd .eq. 0 then text = "VUPDATE on ''node': everything is up to date"
$   if nupd .gt. 0 then text = "VUPDATE on ''node': ''nupd' update(s) or patch(es) available" + -
        ", ''nsec' flagged security; VUPDATE CHECK for details"
$   if nlic .gt. 0 then text = text + "; ''nlic' licence finding(s)"
$ endif
$ write sys$output text
$ if new .eqs. old
$ then
$   write sys$output "VUPDATE_NIGHTLY: no change since the last check"
$   exit (st .or. %X10000000)
$ endif
$ request "''text'"
$ to = f$trnlnm("VUPDATE$NOTIFY_MAIL")
$ report = data + "NIGHTLY.LIS"
$ if bad then report = data + "NIGHTLY_FAILURE.LIS"
$ if to .nes. "" .and. f$search(report) .nes. ""
$ then
$   mail/subject="''text'" 'report' "''to'"
$ endif
$ exit (st .or. %X10000000)
$!
$! submit: queue the job file, with the time as P1, at "after" (sets ok).
$ submit:
$ ok = 0
$ if f$search(jobfile) .eqs. "" then gosub make_jobfile
$ if f$search(jobfile) .eqs. "" then return
$ submit/queue='queue'/after="''after'"/name='jobname'/noprinter -
     /log_file='data'VUPDATE_NIGHTLY.LOG/parameters=("''at'") 'jobfile'
$ if $status then ok = 1
$ return
$!
$! make_jobfile: what the batch job runs (see the top).
$ make_jobfile:
$ open/write/error=make_failed j 'jobfile'
$ write j "$! Made by VUPDATE_NIGHTLY START. Queued jobs hold this file by file ID: do not"
$ write j "$! edit, replace or delete it while VUPDATE_NIGHTLY is queued."
$ q = """"
$ tick = "'"
$ write j "$ @VUPDATE$ROOT:[COM]VUPDATE_NIGHTLY RUN ", q, tick, tick, "p1", tick, q
$ write j "$ exit $status"
$ close j
$ set security/protection=(s:rwed,o:rwed,g:re,w:re) 'jobfile'
$ return
$ make_failed:
$ write sys$error "VUPDATE_NIGHTLY: cannot write ", jobfile
$ return
$!
$! remove_jobs: delete this user's queued VUPDATE_NIGHTLY jobs, or with "all" everyone's
$! (sets removed).
$ remove_jobs:
$ removed = 0
$ junk = f$getqui("CANCEL_OPERATION")
$ qloop:
$ qname = f$getqui("DISPLAY_QUEUE", "QUEUE_NAME", "*", "BATCH,WILDCARD")
$ if qname .eqs. "" then return
$ jloop:
$ jname = f$getqui("DISPLAY_JOB", "JOB_NAME", , "ALL_JOBS")
$ if jname .eqs. "" then goto qloop
$ if jname .nes. jobname then goto jloop
$ owner = f$edit(f$getqui("DISPLAY_JOB", "USERNAME", , "FREEZE_CONTEXT"), "TRIM")
$ if .not. all .and. owner .nes. f$edit(f$getjpi("", "USERNAME"), "TRIM") then goto jloop
$ if f$getqui("DISPLAY_JOB", "JOB_EXECUTING", , "FREEZE_CONTEXT") then goto jloop
$ entry = f$getqui("DISPLAY_JOB", "ENTRY_NUMBER", , "FREEZE_CONTEXT")
$ delete/entry='entry'
$ removed = removed + 1
$ goto jloop
