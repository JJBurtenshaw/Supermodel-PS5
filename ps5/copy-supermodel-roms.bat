@echo off
rem Supermodel PS5: copy the ROM sets Supermodel knows (Config/Games.xml) from
rem this MAME ROMs folder into a "supermodel" subfolder, ready to upload to
rem /data/supermodel/roms. Run it from inside your MAME ROMs folder (or pass
rem that folder as the first argument). Clones need their parent's zip too,
rem and parents are in the list, so both are copied when you have them.
rem Your own ROMs only: nothing is downloaded.
setlocal EnableDelayedExpansion

set "SRC=%~1"
if "%SRC%"=="" set "SRC=%CD%"
set "DST=%SRC%\supermodel"
if not exist "%DST%" mkdir "%DST%"

set "GAMES="
set "GAMES=%GAMES% airwlkrs alien3 alien3j alien3u arabfgt arabfgtj arabfgtu arescue arescuej arescueu bassdx bel"
set "GAMES=%GAMES% brival brivalj darkedge darkedgej dayto2pe daytona daytona2 daytona93 daytonagtx daytonam daytonas daytonase"
set "GAMES=%GAMES% daytonat daytonata dbzvrvs desert dirtdvls dirtdvlsau dirtdvlsg dirtdvlsj dirtdvlsu doa doaa doaab"
set "GAMES=%GAMES% doaae doab dynabb dynabb97 dynamcop dynamcopb dynamcopc dyndeka2 dyndeka2b eca ecaj ecap"
set "GAMES=%GAMES% ecau f1en f1enj f1enu f1lap f1lapj f1lapt fvipers fvipers2 fvipers2o fvipersa fvipersb"
set "GAMES=%GAMES% ga2 ga2j ga2u getbass getbassdx getbassur gunblade harddunk harddunkj harley harleya holo"
set "GAMES=%GAMES% hotd hotdo hotdp hpyagu98 indy500 indy500d indy500to jleague jleagueo jpark jparkj jparkja"
set "GAMES=%GAMES% jparkjc lamachin lastbrnx lastbrnxj lastbrnxu lemans24 lostwsga lostwsgp magtruck manxtt manxttc manxttdx"
set "GAMES=%GAMES% motoraid motoraiddx netmerc oceanhun oceanhuna orunners orunnersj orunnersu overrev overrevb overrevba pltkids"
set "GAMES=%GAMES% pltkidsa powsled powsledm powsledr pro1000 radm radmu radr radrj radru rascot2 rchase2"
set "GAMES=%GAMES% rchase2a schamp scross scrossa scrossu scud scudau scuddx scuddxo scudplus scudplusa segawski"
set "GAMES=%GAMES% sfight sgt24h skichamp skisuprg skytargt slipstrm slipstrmh sonic sonicp spidman spidmanj spidmanu"
set "GAMES=%GAMES% spikeofe spikeout srally2 srally2dx srally2p srally2pa srallyc srallycb srallycc srallycdx srallycdxa stcc"
set "GAMES=%GAMES% stcca stccb stcco svf svfo svs swa swaj swtrilgy swtrilgya swtrilgyp titlef"
set "GAMES=%GAMES% titlefj titlefu topskatr topskatrj topskatru topskatruo vcop vcop2 vcopa vf vf2 vf2a"
set "GAMES=%GAMES% vf2b vf2o vf3 vf3a vf3c vf3tb vformula von von2 von254g von2a von2o"
set "GAMES=%GAMES% vonj vonr vonu vr vs2 vs215 vs215o vs298 vs29815 vs299 vs29915 vs29915a"
set "GAMES=%GAMES% vs29915j vs299a vs299j vs2v991 vstriker vstrikero waverunr wingwar wingwar360 wingwarj wingwaru zerogun"
set "GAMES=%GAMES% zeroguna zerogunaj zerogunj"

set /a FOUND=0
set /a MISSING=0
if exist "%DST%\missing.txt" del "%DST%\missing.txt"
for %%G in (%GAMES%) do (
  if exist "%SRC%\%%G.zip" (
    copy /Y "%SRC%\%%G.zip" "%DST%\" >nul
    echo copied   %%G.zip
    set /a FOUND+=1
  ) else (
    echo %%G.zip>>"%DST%\missing.txt"
    set /a MISSING+=1
  )
)

echo.
echo Copied !FOUND! ROM sets to "%DST%".
echo Not in this folder: !MISSING! (listed in "%DST%\missing.txt").
echo Upload the zips in "%DST%" to /data/supermodel/roms on the PS5.
echo.
pause
