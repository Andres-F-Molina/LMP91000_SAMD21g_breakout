import numpy as np, matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
from scipy.optimize import least_squares
RN, CN, RL = 10e3, 0.9e-6, 10.0
# ---------- CA ----------
a=[]
for l in open('ca_serial_log.csv'):
    p=l.strip().split(',')
    if len(p)>2 and p[1]=='CA' and p[2]!='t_ms': a.append([float(x) for x in p[2:]])
a=np.array(a)  # t_ms,step,idx,bias_mV,adc_mean,min,max,vout,I
np.savetxt('ca_trace.csv',a,delimiter=',',header='t_ms,step,bias_idx,bias_mV,adc_mean,adc_min,adc_max,vout_V,current_uA',comments='',fmt='%g')
rows=[]
for s in np.unique(a[:,1]):
    b=a[a[:,1]==s]; t=b[:,0]-b[0,0]; b2=b[t>500]
    V=b[0,3]; I=b2[:,8].mean(); exp=V/(RN+RL)*1e3
    rows.append([s,V,I,b2[:,8].std(),exp,(I-exp)/exp*100 if V else np.nan, V/I*1e3-RL if V else np.nan, b2[:,5].min(),b2[:,6].max()])
rows=np.array(rows)
np.savetxt('ca_steps.csv',rows,delimiter=',',header='step,bias_mV,I_mean_uA,I_sd_uA,I_expected_10k_uA,err_pct_vs_10k,R_cell_inferred_ohm,adc_min,adc_max',comments='',fmt='%.5g')
nz=rows[:,1]!=0
k=np.polyfit(rows[:,1],rows[:,2],1); Rtot=1e3/k[0]; Rcell=Rtot-RL
print('CA per step:'); [print('  %+6.0f mV  I=%+8.4f uA (sd %.4f) expected %+8.4f  err %+.2f%%  R=%s  adc %d..%d'%(r[1],r[2],r[3],r[4],r[5],'%.0f'%r[6] if r[1] else '-',r[7],r[8])) for r in rows]
print('CA fit: slope -> R_total=%.1f ohm, R_cell=%.1f ohm (%.2f%% vs 10k), intercept %.4f uA'%(Rtot,Rcell,(Rcell-RN)/RN*100,k[1]))
fig,ax=plt.subplots(2,1,figsize=(8,6.5),sharex=True,gridspec_kw={'height_ratios':[1,2]})
t=a[:,0]/1e3
ax[0].step(t,a[:,3],where='post',c='k'); ax[0].set_ylabel('bias (mV)'); ax[0].grid(alpha=.3)
ax[1].plot(t,a[:,8],'o',ms=3,label='measured (LMP91000, 14 kΩ TIA)')
ax[1].step(t,a[:,3]/(RN+RL)*1e3,where='post',c='r',ls='--',lw=1,label='expected V/(10 kΩ + 10 Ω RLoad)')
ax[1].set_ylabel('current (µA)'); ax[1].set_xlabel('time (s)'); ax[1].grid(alpha=.3); ax[1].legend(fontsize=8)
ax[0].set_title('Chronoamperometry, dummy cell 10 kΩ ∥ 0.9 µF — fit R = %.0f Ω (%.1f%% vs nominal)'%(Rcell,(Rcell-RN)/RN*100),fontsize=10)
plt.tight_layout(); plt.savefig('../img/ca_trace.png',dpi=130); plt.close()
# ---------- EIS ----------
e=[];sw=0
for l in open('eis_serial_log.csv'):
    p=l.strip().split(',')
    if len(p)>2 and p[1]=='CFG': sw+=1
    if len(p)>2 and p[1]=='EIS' and p[2]!='freq_Hz': e.append([sw]+[float(x) for x in p[2:15]])
e=np.array(e)
np.savetxt('eis.csv',e,delimiter=',',header='sweep,freq_Hz,Zmag_ohm,phase_deg,Zre_ohm,Zim_ohm,dac_amp_mV,cell_amp_mV,i_amp_uA,n,Ts_us,adc_min,adc_max',comments='',fmt='%g')
m=e[e[:,0]==1]; f=m[:,1]; Z=m[:,4]+1j*m[:,5]
def zrc(f,R,C): return R/(1+2j*np.pi*f*R*C)
Zn=zrc(f,RN,CN)
good=f<=160
def res(p): d=(zrc(f[good],p[0],p[1]*1e-6)-Z[good])/abs(Z[good]); return np.r_[d.real,d.imag]
fit=least_squares(res,[1e4,0.9]).x; Rf,Cf=fit[0],fit[1]*1e-6; fcf=1/(2*np.pi*Rf*Cf)
print('EIS fit 1-160 Hz: R=%.0f ohm C=%.3f uF fc=%.2f Hz (nominal fc %.2f Hz)'%(Rf,Cf*1e6,fcf,1/(2*np.pi*RN*CN)))
print(' f       |Z|meas  |Z|nom  err%%   ph_meas ph_nom dph')
for fi,zi,zn in zip(f,Z,Zn): print('%7.2f %8.0f %8.0f %+6.1f %7.1f %6.1f %+5.1f'%(fi,abs(zi),abs(zn),(abs(zi)-abs(zn))/abs(zn)*100,np.degrees(np.angle(zi)),np.degrees(np.angle(zn)),np.degrees(np.angle(zi))-np.degrees(np.angle(zn))))
ff=np.logspace(0,np.log10(2000),300)
fig,ax=plt.subplots(2,1,figsize=(7.5,7),sharex=True)
hf=e[e[:,0]==2]
ax[0].loglog(f[good],abs(Z[good]),'o',label='measured (valid band)'); ax[0].loglog(f[~good],abs(Z[~good]),'o',mfc='none',c='C0',label='measured >160 Hz (VREF-path lag)')
ax[0].loglog(hf[:,1],hf[:,2],'x',c='gray',label='±50 mV VREF, >500 Hz (not credible)')
ax[0].loglog(ff,abs(zrc(ff,RN,CN)),'r--',label='model 10 kΩ ∥ 0.9 µF'); ax[0].loglog(ff,abs(zrc(ff,Rf,Cf)),'k:',label='fit R=%.2f kΩ, C=%.3f µF'%(Rf/1e3,Cf*1e6))
ax[0].axvline(1/(2*np.pi*RN*CN),c='r',lw=.5); ax[0].set_ylabel('|Z| (Ω)'); ax[0].grid(which='both',alpha=.3); ax[0].legend(fontsize=7)
ax[0].set_title('EIS (LMP91000 + SAMD21), 24% bias, VREF 2.4 V ± 0.30 V, 3.5 kΩ TIA',fontsize=10)
ax[1].semilogx(f[good],np.degrees(np.angle(Z[good])),'o'); ax[1].semilogx(f[~good],np.degrees(np.angle(Z[~good])),'o',mfc='none',c='C0')
ax[1].semilogx(ff,np.degrees(np.angle(zrc(ff,RN,CN))),'r--'); ax[1].semilogx(ff,np.degrees(np.angle(zrc(ff,Rf,Cf))),'k:')
ax[1].set_ylim(-100,10); ax[1].set_ylabel('phase (deg)'); ax[1].set_xlabel('frequency (Hz)'); ax[1].grid(which='both',alpha=.3)
plt.tight_layout(); plt.savefig('../img/eis_bode.png',dpi=130); plt.close()
plt.figure(figsize=(6.5,5.5)); zz=zrc(ff,RN,CN); plt.plot(zz.real,-zz.imag,'r--',label='model 10 kΩ ∥ 0.9 µF')
zf=zrc(ff,Rf,Cf); plt.plot(zf.real,-zf.imag,'k:',label='fit'); plt.plot(Z[good].real,-Z[good].imag,'o',label='measured 1–160 Hz'); plt.plot(Z[~good].real,-Z[~good].imag,'o',mfc='none',c='C0',label='measured 200–400 Hz')
plt.xlabel("Z' (Ω)"); plt.ylabel("−Z'' (Ω)"); plt.axis('equal'); plt.grid(alpha=.3); plt.legend(fontsize=8); plt.title('Nyquist, dummy cell (RLoad subtracted)',fontsize=10)
plt.tight_layout(); plt.savefig('../img/eis_nyquist.png',dpi=130); plt.close()
