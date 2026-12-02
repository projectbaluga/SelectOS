//go:build linux
package main
import("bufio";"bytes";"context";_ "embed";"image";"image/png";"net";"net/http";"io";"encoding/binary";"encoding/json";"errors";"fmt";"os";"os/exec";"path/filepath";"sort";"strconv";"strings";"sync";"sync/atomic";"syscall";"time";"unsafe";"unicode/utf16")
type Brand struct{Name string `json:"name"`;Subtitle string `json:"subtitle"`}
type Rule struct{Match string `json:"match"`;Name string `json:"name"`;Subtitle string `json:"subtitle"`;Order int `json:"order"`}
type Config struct {
 Brand Brand `json:"brand"`
 Default string `json:"default"`
 BootTimeout int `json:"boot_timeout"`
 Hide []string `json:"hide"`
 ShowAll bool `json:"show_all_entries"`
 OS []Rule `json:"os"`
 Network struct { IP string `json:"ip"`; Netmask string `json:"netmask"`; Gateway string `json:"gateway"`; Interface string `json:"interface"` } `json:"network"`
 ControlCenter struct { URL string `json:"url"`; Enabled bool `json:"enabled"` } `json:"control_center"`
}
type Entry struct{Title,Subtitle,Kind,Device,Path,Firmware,Initrd string}
//go:embed assets/SelectOS.psf
var font []byte
//go:embed assets/selectos-mark.png
var logoPNG []byte
var logo image.Image

var ccStatus atomic.Int32
var ccDetail atomic.Value
var stdin = bufio.NewReader(os.Stdin)
var currentSel atomic.Int32
var renderMu sync.Mutex
var countdownLabel string
var settingsEditing bool
var cachedFramebuffer *framebuffer
var framebufferFile *os.File
var framebufferInit bool

func init(){logo,_=png.Decode(bytes.NewReader(logoPNG))}
func attachConsole() {
	needs := false
	for fd:=0;fd<=2;fd++ { var t syscall.Termios; _,_,e:=syscall.Syscall(syscall.SYS_IOCTL,uintptr(fd),uintptr(syscall.TCGETS),uintptr(unsafe.Pointer(&t))); if e!=0 {needs=true;break} }
	if !needs{return}
	c,e:=os.OpenFile("/dev/console",os.O_RDWR,0);if e!=nil{fmt.Fprintf(os.Stderr,"SelectOS: open /dev/console: %v\n",e);return};defer c.Close()
	for fd:=0;fd<=2;fd++ {var t syscall.Termios;_,_,e:=syscall.Syscall(syscall.SYS_IOCTL,uintptr(fd),uintptr(syscall.TCGETS),uintptr(unsafe.Pointer(&t)));if e!=0{if de:=syscall.Dup2(int(c.Fd()),fd);de!=nil{fmt.Fprintf(os.Stderr,"SelectOS: dup2 console fd %d: %v\n",fd,de)}}}
	stdin=bufio.NewReader(os.Stdin)
}
func prepareConsole() error {
	c,err:=os.OpenFile("/dev/console",os.O_RDWR,0);if err!=nil{return fmt.Errorf("open /dev/console: %w",err)}
	defer c.Close()
	for fd:=0;fd<=2;fd++ {if err:=syscall.Dup2(int(c.Fd()),fd);err!=nil{return fmt.Errorf("attach /dev/console to fd %d: %w",fd,err)}}
	stdin=bufio.NewReader(os.Stdin)
	if _,err:=c.Write([]byte("\n"));err!=nil{return fmt.Errorf("trigger console takeover: %w",err)}
	return nil
}
func main(){_ = os.Setenv("PATH","/bin:/sbin");attachConsole();if os.Getpid()!=1{fmt.Fprintln(os.Stderr,"runtime must be PID 1");os.Exit(1)};if e:=run();e!=nil{emergency(e)}}
func run()error{mount("proc","/proc","proc");mount("sysfs","/sys","sysfs");mount("devtmpfs","/dev","devtmpfs");if e:=prepareConsole();e!=nil{fmt.Fprintf(os.Stderr,"SelectOS: console preparation failed: %v\n",e)};mount("efivarfs","/sys/firmware/efi/efivars","efivarfs");for _,m:=range []string{"nls_cp437","nvme","ahci","sd_mod","usb_storage","uas","xhci_pci","ehci_pci","hid","hid_generic","usbhid","vfat","fat","e1000e","igb","r8169","virtio_net"}{if e:=exec.Command("modprobe",m).Run();e!=nil{fmt.Fprintf(os.Stderr,"SelectOS: modprobe %s: %v\n",m,e)}};waitForBlockSettle();esp,e:=findESPWithRetry(25*time.Second);if e!=nil{preRenderError("ESP with gate.marker not found",e);return e};cfg,e:=loadConfig(esp);if e!=nil{preRenderError("gate.json missing/invalid",e);return e};items:=scan(cfg);netErr:=netUp(cfg);if netErr!=nil{ccDetail.Store(netErr.Error());ccStatus.Store(3)};if len(items)==0{items=[]Entry{{Title:"No operating systems found",Subtitle:"No bootable EFI applications detected",Kind:"none"}}};sel:=0;for i,v:=range items{if cfg.Default!=""&&strings.Contains(strings.ToLower(v.Title),strings.ToLower(cfg.Default)){sel=i;break}};currentSel.Store(int32(sel));if cfg.ControlCenter.Enabled&&strings.TrimSpace(cfg.ControlCenter.URL)!=""{ccStatus.Store(1)}else{ccStatus.Store(0)};go sendAudit(cfg,items);countdownCancelled:=false;for{currentSel.Store(int32(sel));k:="";if cfg.BootTimeout>0&&!countdownCancelled&&items[sel].Kind!="none"{for remaining:=cfg.BootTimeout;remaining>0;remaining--{countdownLabel=fmt.Sprintf("Booting %s in %ds...",items[sel].Title,remaining);render(cfg,items,sel);pressed,ready,er:=keyTimeout(time.Second);if er!=nil{return er};if ready{countdownLabel="";countdownCancelled=true;k=pressed;break};if remaining==1{countdownLabel="";if er:=boot(items[sel]);er!=nil{return er};break}}}else{countdownLabel="";render(cfg,items,sel);var er error;k,er=key();if er!=nil{return er}};if k==""{continue};switch k{case "settings":changed,er:=settingsCenter(&cfg,esp,items);if er!=nil{fmt.Println("Settings:",er)};if changed{countdownCancelled=false;if fresh,loadErr:=loadConfig(esp);loadErr==nil{cfg=fresh}else{ccDetail.Store("reload gate.json: "+loadErr.Error());ccStatus.Store(3)};items=scan(cfg);if len(items)==0{items=[]Entry{{Title:"No operating systems found",Subtitle:"No bootable EFI applications detected",Kind:"none"}}};if sel>=len(items){sel=len(items)-1};netErr:=netUp(cfg);if netErr!=nil{ccDetail.Store(netErr.Error());ccStatus.Store(3)};go sendAudit(cfg,items)};case "up","left":if sel>0{sel--};case "down","right":if sel<len(items)-1{sel++};case "enter":if e:=boot(items[sel]);e!=nil{return e}}}}

// netUp configures the selected NIC with DHCP by default, or a static IPv4 address when requested.
func netUp(cfg Config) error {
	iface := strings.TrimSpace(cfg.Network.Interface)
	if iface == "" || iface == "auto" {
		entries, err := os.ReadDir("/sys/class/net")
		if err != nil { return err }
		for _, entry := range entries {
			if entry.Name() != "lo" { iface = entry.Name(); break }
		}
	}
	if iface == "" || iface == "lo" { return errors.New("no usable network interface found") }
	if err := exec.Command("ip", "link", "set", iface, "up").Run(); err != nil { return fmt.Errorf("ip link set %s up: %w", iface, err) }

	if strings.TrimSpace(cfg.Network.IP) == "" {
		ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
		defer cancel()
		if err := exec.CommandContext(ctx, "udhcpc", "-i", iface, "-s", "/bin/udhcpc.script", "-n", "-q", "-T", "3", "-t", "3").Run(); err != nil { return fmt.Errorf("udhcpc on %s: %w", iface, err) }; return nil
	}

	address := strings.TrimSpace(cfg.Network.IP)
	prefix := 32
	if mask := strings.TrimSpace(cfg.Network.Netmask); mask != "" {
		ipMask := net.ParseIP(mask)
		if ipMask == nil || ipMask.To4() == nil { return fmt.Errorf("invalid IPv4 netmask %q", mask) }
		var bits int
		prefix, bits = net.IPMask(ipMask.To4()).Size()
		if bits != 32 { return fmt.Errorf("invalid IPv4 netmask %q", mask) }
	}
	address += "/" + strconv.Itoa(prefix)
	if err := exec.Command("ip", "addr", "add", address, "dev", iface).Run(); err != nil { return fmt.Errorf("ip addr add %s dev %s: %w", address, iface, err) }
	if gateway := strings.TrimSpace(cfg.Network.Gateway); gateway != "" {
		if err := exec.Command("ip", "route", "add", "default", "via", gateway).Run(); err != nil { return fmt.Errorf("ip route add default via %s: %w", gateway, err) }
	}
	return nil
}

func readText(path string) string {
	b, err := os.ReadFile(path)
	if err != nil { return "" }
	return strings.TrimSpace(string(b))
}

func sendAudit(cfg Config, items []Entry) {
	if !cfg.ControlCenter.Enabled || strings.TrimSpace(cfg.ControlCenter.URL) == "" {
		ccDetail.Store("")
		ccStatus.Store(0)
		return
	}
	ccDetail.Store("")
	ccStatus.Store(1)
	finalStatus := int32(3)
	defer func() {
		ccStatus.Store(finalStatus)
		render(cfg, items, int(currentSel.Load()))
	}()
	macs := make([]string, 0)
	ifaces, _ := os.ReadDir("/sys/class/net")
	for _, iface := range ifaces {
		if iface.Name() == "lo" { continue }
		if mac := strings.ToLower(readText(filepath.Join("/sys/class/net", iface.Name(), "address"))); mac != "" { macs = append(macs, mac) }
	}
	machineUUID := readText("/sys/class/dmi/id/product_uuid")
	if machineUUID == "" { machineUUID = readText("/sys/class/dmi/id/product_serial") }
	if machineUUID == "" && len(macs) > 0 { machineUUID = macs[0] }
	cpuModel, cores := "", 0
	if f, err := os.Open("/proc/cpuinfo"); err == nil {
		scanner := bufio.NewScanner(f)
		for scanner.Scan() {
			line := scanner.Text()
			if strings.HasPrefix(line, "model name") && cpuModel == "" {
				if _, value, ok := strings.Cut(line, ":"); ok { cpuModel = strings.TrimSpace(value) }
			}
			if strings.HasPrefix(line, "processor") { cores++ }
		}
		_ = f.Close()
	}
	memoryKB := int64(0)
	if f, err := os.Open("/proc/meminfo"); err == nil {
		scanner := bufio.NewScanner(f)
		for scanner.Scan() {
			if strings.HasPrefix(scanner.Text(), "MemTotal:") {
				fields := strings.Fields(scanner.Text())
				if len(fields) >= 2 { memoryKB, _ = strconv.ParseInt(fields[1], 10, 64) }
				break
			}
		}
		_ = f.Close()
	}
	type diskInfo struct { Name string `json:"name"`; SizeBytes uint64 `json:"size_bytes"` }
	disks := make([]diskInfo, 0)
	blockDevices, _ := os.ReadDir("/sys/class/block")
	for _, device := range blockDevices {
		raw := readText(filepath.Join("/sys/class/block", device.Name(), "size"))
		sectors, err := strconv.ParseUint(raw, 10, 64)
		if err == nil { disks = append(disks, diskInfo{Name: device.Name(), SizeBytes: sectors * 512}) }
	}
	osEntries := make([]string, 0, len(items))
	for _, item := range items { if strings.TrimSpace(item.Title) != "" { osEntries = append(osEntries, item.Title) } }
	bootedAt := time.Now().UTC()
	if uptimeFields := strings.Fields(readText("/proc/uptime")); len(uptimeFields) > 0 {
		if uptimeSeconds, err := strconv.ParseFloat(uptimeFields[0], 64); err == nil && uptimeSeconds >= 0 {
			bootedAt = bootedAt.Add(-time.Duration(uptimeSeconds * float64(time.Second)))
		}
	}
	payload := map[string]any{
		"machine_uuid": machineUUID,
		"hostname": readText("/proc/sys/kernel/hostname"),
		"cpu": map[string]any{"model_name": cpuModel, "core_count": cores},
		"memory_kb": memoryKB, "disks": disks, "macs": macs,
		"os_entries": osEntries, "booted_at": bootedAt.Format(time.RFC3339Nano),
	}
	if machineUUID == "" { ccDetail.Store("no machine UUID"); return }
	body, err := json.Marshal(payload)
	if err != nil { ccDetail.Store("marshal inventory: "+err.Error()); return }
	url := strings.TrimRight(strings.TrimSpace(cfg.ControlCenter.URL), "/") + "/v1/inventory"
	client := &http.Client{Timeout: 5 * time.Second}
	resp, err := client.Post(url, "application/json", bytes.NewReader(body))
	if err != nil { ccDetail.Store("POST: "+err.Error()); return }
	_, _ = io.Copy(io.Discard, resp.Body)
	_ = resp.Body.Close()
	if resp.StatusCode < http.StatusOK || resp.StatusCode >= http.StatusMultipleChoices {
		ccDetail.Store("server returned "+resp.Status)
		return
	}
	ccDetail.Store("")
	finalStatus = 2
}

func mount(s,d,t string){_=os.MkdirAll(d,0755);_=exec.Command("mount","-t",t,s,d).Run()}
func partitions()[]string{ds,_:=os.ReadDir("/sys/class/block");var a []string;for _,d:=range ds{if _,e:=os.Stat(filepath.Join("/sys/class/block",d.Name(),"partition"));e==nil{a=append(a,"/dev/"+d.Name())}};sort.Strings(a);return a}
func findESP()(string,error){for _,d:=range partitions(){p:="/run/esp-"+filepath.Base(d);_=os.MkdirAll(p,0755);if exec.Command("mount","-t","vfat","-o","ro",d,p).Run()==nil{if _,e:=os.Stat(filepath.Join(p,"gate.marker"));e==nil{return p,nil};_=exec.Command("umount",p).Run()}};return "",errors.New("ESP with gate.marker was not found")}
func findESPWithRetry(timeout time.Duration)(string,error){
	deadline:=time.Now().Add(timeout);var lastErr error
	for {p,err:=findESP();if err==nil{return p,nil};lastErr=err;if !time.Now().Before(deadline){break};time.Sleep(500*time.Millisecond)}
	return "",fmt.Errorf("ESP discovery timed out after %s: %w",timeout,lastErr)
}
func waitForBlockSettle(){
	const interval=250*time.Millisecond
	last:="";stable:=0;deadline:=time.Now().Add(3*time.Second)
	for time.Now().Before(deadline){parts:=partitions();signature:=strings.Join(parts,"\n");if signature!=""&&signature==last{stable++}else{stable=0};last=signature;if stable>=3{return};time.Sleep(interval)}
}
func loadConfig(p string)(Config,error){var c Config;b,e:=os.ReadFile(filepath.Join(p,"gate.json"));if e!=nil{return c,e};e=json.Unmarshal(b,&c);if c.Brand.Name==""{c.Brand.Name="SelectOS"};if c.Brand.Subtitle==""{c.Brand.Subtitle="Choose an operating system"};return c,e}
func scan(c Config)[]Entry{var all,fallback []Entry;for _,d:=range partitions(){p:="/run/scan-"+filepath.Base(d);_=os.MkdirAll(p,0755);if exec.Command("mount","-t","vfat","-o","ro",d,p).Run()==nil{if _,e:=os.Stat(filepath.Join(p,"gate.marker"));e==nil{_=exec.Command("umount",p).Run();continue};_=filepath.WalkDir(p,func(q string,de os.DirEntry,e error)error{if e!=nil||de.IsDir(){return nil};z:=strings.ToLower(filepath.ToSlash(q));if strings.HasSuffix(z,".efi"){title,kind:="EFI application","efi";if strings.Contains(z,"/efi/microsoft/boot/bootmgfw.efi"){title,kind="Windows","windows"};if strings.Contains(z,"/efi/ubuntu/"){title="Ubuntu"};entry:=Entry{Title:title,Subtitle:d,Kind:kind,Device:d,Path:strings.TrimPrefix(q,p)};if title=="EFI application"||title=="UEFI application"{fallback=append(fallback,entry);if c.ShowAll{all=append(all,entry)};return nil};all=append(all,entry)};return nil});_=exec.Command("umount",p).Run();continue};if exec.Command("mount","-o","ro",d,p).Run()==nil{_=filepath.WalkDir(p,func(q string,de os.DirEntry,e error)error{if e==nil&&!de.IsDir()&&strings.HasPrefix(filepath.Base(q),"vmlinuz"){data,re:=os.ReadFile(q);if re==nil{cache:="/run/selectos-kernels";_=os.MkdirAll(cache,0700);target:=filepath.Join(cache,filepath.Base(d)+"-"+filepath.Base(q));if os.WriteFile(target,data,0600)==nil{initrd:="";version:=strings.TrimPrefix(filepath.Base(q),"vmlinuz");for _,candidate:=range []string{"initrd.img"+version,"initramfs"+version+".img"}{source:=filepath.Join(filepath.Dir(q),candidate);if raw,er:=os.ReadFile(source);er==nil{initrd=target+".initrd";_=os.WriteFile(initrd,raw,0600);break}};all=append(all,Entry{Title:"Linux "+filepath.Base(q),Subtitle:d,Kind:"kernel",Path:target,Initrd:initrd})}}};return nil});_=exec.Command("umount",p).Run()}}
all=append(all,firmware()...);for i:=range all{if all[i].Kind!="windows"&&all[i].Kind!="efi"{continue};needle:=strings.ToLower(all[i].Title);if all[i].Kind=="windows"{needle="windows"};for _,fw:=range all{if fw.Kind=="firmware"&&strings.Contains(strings.ToLower(fw.Title),needle){all[i].Kind="firmware";all[i].Firmware=fw.Firmware;break}}};seen:=map[string]bool{};out:=all[:0];for _,v:=range all{k:=v.Kind+v.Device+v.Path+v.Firmware;if seen[k]||hidden(c.Hide,v.Title){continue};seen[k]=true;for _,r:=range c.OS{if r.Match!=""&&strings.Contains(strings.ToLower(v.Title),strings.ToLower(r.Match)){if r.Name!=""{v.Title=r.Name};if r.Subtitle!=""{v.Subtitle=r.Subtitle}}};if hidden(c.Hide,v.Title){continue};out=append(out,v)};rank:=func(v Entry)int{for _,r:=range c.OS{if r.Order>0&&r.Name!=""&&strings.EqualFold(v.Title,r.Name){return r.Order}};return 100000};sort.SliceStable(out,func(i,j int)bool{ri,rj:=rank(out[i]),rank(out[j]);if ri!=rj{return ri<rj};return out[i].Title<out[j].Title});if len(out)==0{out=append(out,fallback...)};return out}
func hidden(h []string,s string)bool{for _,p:=range h{if strings.EqualFold(p,s)||(p!=""&&strings.Contains(strings.ToLower(s),strings.ToLower(p))){return true}};return false}
func firmware()[]Entry{var a []Entry;fs,_:=filepath.Glob("/sys/firmware/efi/efivars/Boot????-*");for _,f:=range fs{b,e:=os.ReadFile(f);if e!=nil||len(b)<8{continue};u:=[]uint16{};for i:=6;i+1<len(b);i+=2{n:=binary.LittleEndian.Uint16(b[i:]);if n==0{break};u=append(u,n)};s:=string(utf16.Decode(u));if s!=""{a=append(a,Entry{Title:s,Subtitle:"UEFI firmware entry",Kind:"firmware",Firmware:strings.ToUpper(filepath.Base(f)[4:8])})}};return a}
func render(c Config,a []Entry,n int){renderMu.Lock();defer renderMu.Unlock();if drawFramebuffer(c,a,n){return};fmt.Print(string([]byte{27})+"[2J"+string([]byte{27})+"[H");fmt.Printf("%s\n%s\n\n",c.Brand.Name,c.Brand.Subtitle);for i,v:=range a{m:="  ";if i==n{m="> "};fmt.Printf("%s%d. %s — %s\n",m,i+1,v.Title,v.Subtitle)};fmt.Print("\nUse arrow keys to choose. Press Enter to start. Press S for Settings.\n");if countdownLabel!=""{fmt.Println(countdownLabel)};if line,_:=connectionStatus();line!=""{fmt.Println(line)}}
type fbChannel struct { offset,length uint32 }
type framebuffer struct { pixels []byte; backbuf []byte; rowbuf []byte; width,height,stride int; red,green,blue,transp fbChannel }
func getFramebuffer(f *os.File)(*framebuffer,error){
	var v [160]byte
	_,_,eno:=syscall.Syscall(syscall.SYS_IOCTL,f.Fd(),0x4600,uintptr(unsafe.Pointer(&v[0])))
	if eno!=0{return nil,eno}
	// Ask the driver for a modern 32-bit mode; unsupported modes leave the
	// current mode untouched. Keep the current mode if either request fails.
	for _,mode:=range [][2]uint32{{1280,720},{1920,1080}} {
		candidate:=v
		binary.LittleEndian.PutUint32(candidate[0:4],mode[0])
		binary.LittleEndian.PutUint32(candidate[4:8],mode[1])
		binary.LittleEndian.PutUint32(candidate[8:12],mode[0])
		binary.LittleEndian.PutUint32(candidate[12:16],mode[1])
		binary.LittleEndian.PutUint32(candidate[24:28],32)
		_,_,setErr:=syscall.Syscall(syscall.SYS_IOCTL,f.Fd(),0x4601,uintptr(unsafe.Pointer(&candidate[0])))
		if setErr==0 { v=[160]byte{}; _,_,eno=syscall.Syscall(syscall.SYS_IOCTL,f.Fd(),0x4600,uintptr(unsafe.Pointer(&v[0]))); if eno==0 { break } }
	}
	var fixed [128]byte;_,_,eno=syscall.Syscall(syscall.SYS_IOCTL,f.Fd(),0x4602,uintptr(unsafe.Pointer(&fixed[0])));if eno!=0{return nil,eno}
	ch:=func(o int)fbChannel{return fbChannel{binary.LittleEndian.Uint32(v[o:o+4]),binary.LittleEndian.Uint32(v[o+4:o+8])}}
	fb:=&framebuffer{width:int(binary.LittleEndian.Uint32(v[0:4])),height:int(binary.LittleEndian.Uint32(v[4:8])),stride:int(binary.LittleEndian.Uint32(fixed[48:52])),red:ch(32),green:ch(44),blue:ch(56),transp:ch(68)}
	bpp:=int(binary.LittleEndian.Uint32(v[24:28]));smem:=int(binary.LittleEndian.Uint32(fixed[24:28]))
	if fb.width<320||fb.height<200||bpp!=32||fb.stride<fb.width*4||smem<=0||smem<fb.stride*fb.height||fb.red.length!=8||fb.green.length!=8||fb.blue.length!=8||(fb.transp.length!=0&&fb.transp.length!=8)||fb.red.offset+8>32||fb.green.offset+8>32||fb.blue.offset+8>32||(fb.transp.length==8&&fb.transp.offset+8>32){return nil,errors.New("unsupported framebuffer layout")}
	pixels,err:=syscall.Mmap(int(f.Fd()),0,smem,syscall.PROT_READ|syscall.PROT_WRITE,syscall.MAP_SHARED);if err!=nil{return nil,err};fb.pixels=pixels;fb.backbuf=make([]byte,fb.stride*fb.height);fb.rowbuf=make([]byte,fb.stride);return fb,nil
}
func packPixel(fb *framebuffer,r,g,b,a uint32)uint32{
	p:=((r&255)<<fb.red.offset)|((g&255)<<fb.green.offset)|((b&255)<<fb.blue.offset)
	if fb.transp.length==8{p|=(a&255)<<fb.transp.offset}else{p|=0xff000000};return p
}
func acquireFramebuffer() *framebuffer {
	if framebufferInit { return cachedFramebuffer }
	framebufferInit=true
	f,err:=os.OpenFile("/dev/fb0",os.O_RDWR,0);if err!=nil{return nil}
	fb,err:=getFramebuffer(f);if err!=nil{_ = f.Close();return nil}
	// Keep both the descriptor and mapping alive for the lifetime of the UI.
	cachedFramebuffer=fb
	framebufferFile=f
	return cachedFramebuffer
}
func beginFrame(fb *framebuffer) []byte { original:=fb.pixels; fb.pixels=fb.backbuf; return original }
func endFrame(fb *framebuffer,original []byte) { copy(original,fb.backbuf); fb.pixels=original }
func drawFramebuffer(c Config,a []Entry,selected int)bool{
	fb:=acquireFramebuffer();if fb==nil{return false};original:=beginFrame(fb);defer endFrame(fb,original);w,h:=fb.width,fb.height
	rect(fb,0,0,w,h,0x000b1426);if logo!=nil{logoY:=h/24;blitPNG(fb,(w-96)/2,logoY,logo)}
	drawPSFCentered(fb,h*17/100,c.Brand.Name,0x00ffffff,3);drawPSFCentered(fb,h*24/100,c.Brand.Subtitle,0x008a9bb8,1)
	cardW:=w-64;if cardW>560{cardW=560};if cardW<220{cardW=w-32};cardX:=(w-cardW)/2;cardH:=58;gap:=10;footerY:=h-34
	listH:=len(a)*cardH;if len(a)>0{listH+=(len(a)-1)*gap};listY:=h*29/100;if listY+listH>footerY-12{listY=footerY-12-listH};if listY<h*26/100{listY=h*26/100}
	for i,v:=range a{y:=listY+i*(cardH+gap);if y+cardH>footerY-8{break};panel:=uint32(0x0016233a);if i==selected{panel=0x002f5fe0};rect(fb,cardX,y,cardW,cardH,panel);if i==selected{rect(fb,cardX,y,2,cardH,0x005b9bff)};tx:=cardX+22;drawPSF(fb,tx,y+9,v.Title,0x00ffffff,1);drawPSF(fb,tx,y+32,v.Subtitle,0x00c0cbe0,1)}
	footer:="Up/Down: choose  Enter: boot  S: Settings";if countdownLabel!=""{footer=countdownLabel};drawPSFCentered(fb,footerY,footer,0x008a9bb8,1);if line,color:=connectionStatus();line!=""{drawPSFCentered(fb,footerY+14,line,color,1)};return true
}
func preRenderError(message string,cause error){
	if fb:=acquireFramebuffer();fb!=nil{original:=beginFrame(fb);rect(fb,0,0,fb.width,fb.height,0x00100808);drawPSFCentered(fb,fb.height/3,"SelectOS RECOVERY",0x00ffffff,2);drawPSFCentered(fb,fb.height/3+fb.height/16,message,0x00ffaaaa,1);detail:=cause.Error();if len(detail)>100{detail=detail[:97]+"..."};drawPSFCentered(fb,fb.height/3+fb.height/10,detail,0x00dddddd,1);endFrame(fb,original);return}
	fmt.Printf("\033[2J\033[HSelectOS RECOVERY\n\n%s\nError: %v\n",message,cause)
}
func connectionStatus()(string,uint32){switch ccStatus.Load(){case 1:return "Central Center: Connecting...",0x008a9bb8;case 2:return "Central Center: Connected",0x0033cc66;case 3:line:="Central Center: Offline";if detail,ok:=ccDetail.Load().(string);ok&&detail!=""{line+=" — "+detail};if len(line)>80{line=line[:77]+"..."};return line,0x00cc5555;default:return "",0}}

func blitPNG(fb *framebuffer,dstX,dstY int,img image.Image){
	if img==nil{return};bounds:=img.Bounds();sw,sh:=bounds.Dx(),bounds.Dy();if sw<=0||sh<=0{return};const size=96
	for dy:=0;dy<size;dy++{y:=dstY+dy;if y<0||y>=fb.height{continue};fy:=(float64(dy)+0.5)*float64(sh)/size-0.5;if fy<0{fy=0};y0:=int(fy);y1:=y0+1;if y1>=sh{y1=sh-1};wy:=fy-float64(y0)
		for dx:=0;dx<size;dx++{x:=dstX+dx;if x<0||x>=fb.width{continue};fx:=(float64(dx)+0.5)*float64(sw)/size-0.5;if fx<0{fx=0};x0:=int(fx);x1:=x0+1;if x1>=sw{x1=sw-1};wx:=fx-float64(x0)
			c00:=img.At(bounds.Min.X+x0,bounds.Min.Y+y0);c10:=img.At(bounds.Min.X+x1,bounds.Min.Y+y0);c01:=img.At(bounds.Min.X+x0,bounds.Min.Y+y1);c11:=img.At(bounds.Min.X+x1,bounds.Min.Y+y1)
			mix:=func(a,b,c,d uint32)uint32{return uint32(float64(a)*(1-wx)*(1-wy)+float64(b)*wx*(1-wy)+float64(c)*(1-wx)*wy+float64(d)*wx*wy+0.5)}
			r0,g0,b0,a0:=c00.RGBA();r1,g1,b1,a1:=c10.RGBA();r2,g2,b2,a2:=c01.RGBA();r3,g3,b3,a3:=c11.RGBA();r,g,b,a:=mix(r0,r1,r2,r3),mix(g0,g1,g2,g3),mix(b0,b1,b2,b3),mix(a0,a1,a2,a3);if a==0{continue};o:=y*fb.stride+x*4
			old:=binary.LittleEndian.Uint32(fb.pixels[o:o+4]);extract:=func(v uint32,ch fbChannel)uint32{if ch.length==0{return 0};return (v>>ch.offset)&255}
			or,og,ob:=extract(old,fb.red),extract(old,fb.green),extract(old,fb.blue);aa:=a/257;blend:=func(src,dst uint32)uint32{v:=src/257+(dst*(255-aa)+127)/255;if v>255{v=255};return v}
			p:=packPixel(fb,blend(r,or),blend(g,og),blend(b,ob),255);binary.LittleEndian.PutUint32(fb.pixels[o:o+4],p)
		}
	}
}
func psfWidth(s string,scale int)int{
 width:=8
 if len(font)>4&&binary.LittleEndian.Uint32(font[:4])==0x864ab572{width=int(binary.LittleEndian.Uint32(font[28:32]))}
 if scale<1{scale=1};n:=len([]rune(s));if n==0{return 0};return (n*(width+1)-1)*scale
}
func drawPSFCentered(fb *framebuffer,y int,s string,c uint32,scale int){x:=(fb.width-psfWidth(s,scale))/2;if x<0{x=0};drawPSF(fb,x,y,s,c,scale)}
func rect(fb *framebuffer,x,y,rw,rh int,c uint32){
	if rw<=0||rh<=0{return};if x<0{rw+=x;x=0};if y<0{rh+=y;y=0};if x>=fb.width||y>=fb.height{return};if x+rw>fb.width{rw=fb.width-x};if y+rh>fb.height{rh=fb.height-y};if rw<=0||rh<=0{return}
	p:=packPixel(fb,(c>>16)&255,(c>>8)&255,c&255,255);row:=fb.rowbuf;if len(row)<rw*4{row=make([]byte,rw*4);fb.rowbuf=row};for i:=0;i<rw;i++{binary.LittleEndian.PutUint32(row[i*4:i*4+4],p)};for yy:=y;yy<y+rh;yy++{off:=yy*fb.stride+x*4;copy(fb.pixels[off:off+rw*4],row[:rw*4])}
}
func drawPSF(fb *framebuffer,x,y int,s string,c uint32,scale int){
	if len(font)<32{return};charsize:=0;height:=0;width:=8;offset:=32;glyphs:=256
	if len(font)>4&&binary.LittleEndian.Uint32(font[:4])==0x864ab572{offset=int(binary.LittleEndian.Uint32(font[8:12]));charsize=int(binary.LittleEndian.Uint32(font[20:24]));height=int(binary.LittleEndian.Uint32(font[24:28]));width=int(binary.LittleEndian.Uint32(font[28:32]));glyphs=int(binary.LittleEndian.Uint32(font[16:20]))}else if len(font)>4&&font[0]==0x36&&font[1]==0x04{charsize=int(font[3]);height=charsize;offset=4;if font[2]&1!=0{glyphs=512}}else{return}
	if width<1||height<1||charsize<1{return};for _,r:=range s{n:=int(r);if n<0||n>=glyphs{n=int('?')};start:=offset+n*charsize;if start+charsize>len(font){x+=(width+1)*scale;continue};for yy:=0;yy<height;yy++{row:=font[start+yy*((width+7)/8)];for xx:=0;xx<width;xx++{if row&(1<<uint(xx%8))!=0{rect(fb,x+xx*scale,y+yy*scale,scale,scale,c)}}};x+=(width+1)*scale}
}
func key() (string, error) {
	fd := uintptr(os.Stdin.Fd())
	var old syscall.Termios
	_, _, e := syscall.Syscall(syscall.SYS_IOCTL, fd, uintptr(syscall.TCGETS), uintptr(unsafe.Pointer(&old)))
	if e != 0 { return "", e }
	raw := old
	raw.Lflag &^= syscall.ICANON | syscall.ECHO
	raw.Cc[syscall.VMIN] = 1
	_, _, e = syscall.Syscall(syscall.SYS_IOCTL, fd, uintptr(syscall.TCSETS), uintptr(unsafe.Pointer(&raw)))
	if e != 0 { return "", e }
	defer syscall.Syscall(syscall.SYS_IOCTL, fd, uintptr(syscall.TCSETS), uintptr(unsafe.Pointer(&old)))
	b, err := stdin.ReadByte()
	if err != nil { return "", err }
	if b == 13 || b == 10 { return "enter", nil }
	if b == 8 || b == 127 { return "backspace", nil }
	if !settingsEditing && (b == 's' || b == 'S') { return "settings", nil }
	if b == 27 {
		// Escape may be a standalone key or the prefix of an ANSI sequence.
		// Prefer bytes already buffered by bufio, otherwise wait briefly for
		// the terminal to deliver a continuation before treating it as Esc.
		if stdin.Buffered() == 0 {
			selectFD := int(fd)
			if selectFD < 0 || selectFD >= 1024 { return "esc", nil }
			var set syscall.FdSet
			set.Bits[selectFD/64] |= int64(1) << uint(selectFD%64)
			tv := syscall.NsecToTimeval((75 * time.Millisecond).Nanoseconds())
			ready, selectErr := syscall.Select(selectFD+1, &set, nil, nil, &tv)
			if selectErr != nil || ready == 0 { return "esc", nil }
		}
		x, err := stdin.ReadByte()
		if err != nil { return "esc", nil }
		switch x {
		case '[':
			y, err := stdin.ReadByte()
			if err != nil { return "", nil }
			switch y {
			case 'A': return "up", nil
			case 'B': return "down", nil
			case 'C': return "right", nil
			case 'D': return "left", nil
			case '[':
				z, err := stdin.ReadByte()
				if err == nil && z == 'B' { return "settings", nil }
			case '1':
				z, err := stdin.ReadByte()
				if err == nil && z == '2' { end, endErr := stdin.ReadByte(); if endErr == nil && end == '~' { return "settings", nil } }
			}
		case 'O':
			y, err := stdin.ReadByte()
			if err == nil && y == 'Q' { return "settings", nil }
		}
		return "", nil
	}
	if b >= 32 && b <= 126 { return string(rune(b)), nil }
	return "", nil
}
func boot(v Entry)error{if v.Kind=="none"{return nil};if v.Kind=="firmware"{n,e:=strconv.ParseUint(v.Firmware,16,16);if e!=nil{return e};p:="/sys/firmware/efi/efivars/BootNext-8be4df61-93ca-11d2-aa0d-00e098032b8c";b:=make([]byte,6);binary.LittleEndian.PutUint32(b,7);binary.LittleEndian.PutUint16(b[4:],uint16(n));if e=os.WriteFile(p,b,0600);e!=nil{return e};return exec.Command("reboot").Run()};if v.Kind=="efi"||v.Kind=="windows"{return fmt.Errorf("Select the matching UEFI firmware entry for %s",v.Title)};if v.Kind=="kernel"{args:=[]string{"-l",v.Path,"--reuse-cmdline"};if v.Initrd!=""{args=append(args,"--initrd="+v.Initrd)};if e:=exec.Command("kexec",args...).Run();e!=nil{return e};return exec.Command("kexec","-e").Run()};return errors.New("Unsupported boot target")}
func emergency(e error) {
	c,openErr:=os.OpenFile("/dev/console",os.O_RDWR,0)
	if openErr!=nil {fmt.Fprintf(os.Stderr,"SelectOS RECOVERY: cannot open /dev/console: %v\nOriginal error: %v\n",openErr,e);for{time.Sleep(time.Hour)}}
	defer c.Close()
	fmt.Fprintf(c,"\n========================================\n  SelectOS RECOVERY\n========================================\nError: %v\nStarting emergency shell...\n",e)
	shell:=func(path string,args ...string)error{cmd:=exec.Command(path,args...);cmd.Stdin=c;cmd.Stdout=c;cmd.Stderr=c;return cmd.Run()}
	if err:=shell("/bin/sh");err!=nil{fmt.Fprintf(c,"SelectOS RECOVERY: /bin/sh failed: %v\nTrying /bin/busybox sh...\n",err);if fallback:=shell("/bin/busybox","sh");fallback!=nil{fmt.Fprintf(c,"SelectOS RECOVERY: /bin/busybox sh failed: %v\n",fallback)}}
	fmt.Fprintln(c,"SelectOS RECOVERY: emergency shell exited; system will remain halted.")
	for{time.Sleep(time.Hour)}
}


// saveConfig safely updates gate.json on the mounted ESP and restores its read-only state.
func saveConfig(cfg Config, esp string) error {
	device := ""
	for _, part := range partitions() {
		if filepath.Clean("/run/esp-"+filepath.Base(part)) == filepath.Clean(esp) { device = part; break }
	}
	if device == "" { return errors.New("could not identify mounted ESP partition") }
	if err := exec.Command("mount", "-o", "remount,rw", esp).Run(); err != nil { return fmt.Errorf("remount ESP read-write: %w", err) }
	remountedRW := true
	remountRO := func() error { err := exec.Command("mount", "-o", "remount,ro", esp).Run(); if err == nil { remountedRW = false }; return err }
	defer func() { if remountedRW { _ = remountRO() } }()
	data, err := json.MarshalIndent(cfg, "", "  ")
	if err != nil { return err }
	tmp := filepath.Join(esp, "gate.json.tmp")
	if err = os.WriteFile(tmp, append(data, '\n'), 0644); err != nil { return fmt.Errorf("write gate.json.tmp: %w", err) }
	if err = os.Rename(tmp, filepath.Join(esp, "gate.json")); err != nil { _ = os.Remove(tmp); return fmt.Errorf("replace gate.json: %w", err) }
	syscall.Sync()
	if err = remountRO(); err != nil { return fmt.Errorf("remount ESP read-only: %w", err) }
	return nil
}

var settingsCategories = []string{"Central Center", "Network", "Boot", "System"}

func settingsCenter(cfg *Config, esp string, items []Entry) (bool, error) {
	original, _ := json.Marshal(cfg)
	changed := false
	settingsSelected = 0
	settingsExitDiscard = false
	for {
		drawSettingsMenu("Settings", settingsCategories, settingsSelected, "Up/Down: select  Enter: open  Esc: picker")
		k, err := key(); if err != nil { return changed, err }
		switch k {
		case "up", "left": settingsMenuMove(-1)
		case "down", "right": settingsMenuMove(1)
		case "enter":
			switch settingsMenuSelection() {
			case 0: if settingsCategory(cfg, "Central Center", esp, items) { changed = true }
			case 1: if settingsCategory(cfg, "Network", esp, items) { changed = true }
			case 2: if settingsCategory(cfg, "Boot", esp, items) { changed = true }
			case 3: if settingsCategory(cfg, "System", esp, items) { if settingsExitDiscard { _ = json.Unmarshal(original, cfg); return false, nil }; return true, nil }
			}
		case "esc":
			if settingsDirty(original, *cfg) {
				if settingsConfirm("Save changes before returning? (Y/N)") {
					if err := saveConfig(*cfg, esp); err != nil { settingsMessage("Save failed: "+err.Error()); return false, err }
					changed = true
				} else if settingsConfirm("Discard changes? (Y/N)") { return false, nil } else { continue }
			}
			return changed, nil
		}
	}
}

var settingsSelected int
var settingsExitDiscard bool
func settingsMenuMove(delta int) { settingsSelected += delta; if settingsSelected < 0 { settingsSelected = 0 }; if settingsSelected > 3 { settingsSelected = 3 } }
func settingsMenuSelection() int { return settingsSelected }
func settingsDirty(before []byte, cfg Config) bool { now, _ := json.Marshal(cfg); return !bytes.Equal(before, now) }

func settingsCategory(cfg *Config, category, esp string, items []Entry) bool {
	before, _ := json.Marshal(cfg)
	selected := 0
	for {
		rows := settingsRows(cfg, category)
		drawSettingsMenu(category, rows, selected, "Up/Down: select  Enter/Space: change  Esc: back")
		k, err := key(); if err != nil { return false }
		switch k {
		case "up": if selected > 0 { selected-- }
		case "down": if selected < len(rows)-1 { selected++ }
		case "esc": return settingsDirty(before, *cfg)
		case "enter", " ":
			if selected >= len(rows) { continue }
			switch category {
			case "Central Center":
				switch selected {
				case 0: cfg.ControlCenter.Enabled = !cfg.ControlCenter.Enabled
				case 1: if v,ok:=editText("Server URL",cfg.ControlCenter.URL);ok { cfg.ControlCenter.URL=v }
				case 3: if netErr:=netUp(*cfg);netErr!=nil{ccDetail.Store(netErr.Error());ccStatus.Store(3);settingsMessage("Network error: "+netErr.Error())}else{ccStatus.Store(1);go sendAudit(*cfg,items);settingsMessage("Connectivity check started")}
				}
			case "Network":
				switch selected {
				case 0: if strings.TrimSpace(cfg.Network.IP)=="" { cfg.Network.IP="192.168.1.100"; if cfg.Network.Netmask=="" {cfg.Network.Netmask="255.255.255.0"} } else {cfg.Network.IP="";cfg.Network.Netmask="";cfg.Network.Gateway=""}
				case 1: if v,ok:=editText("IP Address",cfg.Network.IP);ok {cfg.Network.IP=v}
				case 2: if v,ok:=editText("Netmask",cfg.Network.Netmask);ok {cfg.Network.Netmask=v}
				case 3: if v,ok:=editText("Gateway",cfg.Network.Gateway);ok {cfg.Network.Gateway=v}
				case 4: cfg.Network.Interface=nextInterface(cfg.Network.Interface)
				case 6: if err:=netUp(*cfg);err!=nil {ccDetail.Store(err.Error());ccStatus.Store(3);settingsMessage("Network error: "+err.Error())} else {ccStatus.Store(1);go sendAudit(*cfg,items);settingsMessage("Network reconnect started")}
				}
			case "Boot":
				switch selected {
				case 0: cfg.Default=nextDefault(cfg.Default,items)
				case 1: if v,ok:=editText("Boot timeout (seconds)",strconv.Itoa(cfg.BootTimeout));ok {n,e:=strconv.Atoi(v);if e==nil&&n>=0{cfg.BootTimeout=n}}
				case 2: if v,ok:=editText("Hidden entries (comma separated)",strings.Join(cfg.Hide,", "));ok {cfg.Hide=nil;for _,p:=range strings.Split(v,","){p=strings.TrimSpace(p);if p!=""{cfg.Hide=append(cfg.Hide,p)}}}
				}
			case "System":
				switch selected {
				case 0: settingsMachineInfo(items)
				case 1: if settingsConfirm("Reboot now? (Y/N)") {_=exec.Command("reboot").Run()}
				case 2: if err:=saveConfig(*cfg, esp);err!=nil {settingsMessage("Save failed: "+err.Error()); return false} else {settingsMessage("Settings saved"); return true}
				case 3: if settingsConfirm("Discard all unsaved changes? (Y/N)") { settingsExitDiscard=true; return true }
				}
			}
		}
	}
}

func settingsRows(c *Config, category string) []string {
	switch category {
	case "Central Center":
		status:="Offline";if ccStatus.Load()==1{status="Connecting"}else if ccStatus.Load()==2{status="Connected"}
		return []string{"Enabled: "+strconv.FormatBool(c.ControlCenter.Enabled),"Server URL: "+c.ControlCenter.URL,"Status: "+status,"Retry now"}
	case "Network":
		mode:="Static";if strings.TrimSpace(c.Network.IP)==""{mode="DHCP"}
		return []string{"Mode: "+mode,"IP Address: "+c.Network.IP,"Netmask: "+c.Network.Netmask,"Gateway: "+c.Network.Gateway,"Interface: "+networkInterface(c.Network.Interface),"MAC Address: "+interfaceMAC(c.Network.Interface),"Apply & reconnect"}
	case "Boot":
		return []string{"Default OS: "+defaultLabel(c.Default),"Boot timeout: "+strconv.Itoa(c.BootTimeout)+"s","Hidden entries: "+strings.Join(c.Hide,", ")}
	default:
		return []string{"Machine info","Reboot","Save & Exit","Discard & Exit"}
	}
}

func drawSettingsMenu(title string,rows []string,selected int,footer string){
	renderMu.Lock();defer renderMu.Unlock()
	if fb:=acquireFramebuffer();fb!=nil{original:=beginFrame(fb);w,h:=fb.width,fb.height;rect(fb,0,0,w,h,0x000b1426);if logo!=nil{blitPNG(fb,(w-48)/2,h/32,logo)};drawPSFCentered(fb,h*16/100,title,0x00ffffff,2);cw:=w-64;if cw>560{cw=560};x:=(w-cw)/2;y:=h*22/100
		for i,row:=range rows{yy:=y+i*46;panel:=uint32(0x0016233a);if i==selected{panel=0x002f5fe0};rect(fb,x,yy,cw,38,panel);if i==selected{rect(fb,x,yy,3,38,0x005b9bff)};drawPSF(fb,x+16,yy+12,"> "+row,0x00ffffff,1)};drawPSFCentered(fb,h-h/24,footer,0x008a9bb8,1);endFrame(fb,original);return}
	fmt.Print("\033[2J\033[H");fmt.Printf("=== %s ===\n\n",title);for i,row:=range rows{prefix:="  ";if i==selected{prefix="> "};fmt.Printf("%s%d. %s\n",prefix,i+1,row)};fmt.Printf("\n%s\n",footer)
}
func settingsMessage(msg string) { drawSettingsMenu("Settings",[]string{msg,"Press any key"},0,"");_,_=key() }
func settingsConfirm(prompt string) bool {drawSettingsMenu("Confirm",[]string{prompt,"Y = yes   N/Esc = no"},0,"");for{ k,_:=key();if strings.EqualFold(k,"y"){return true};if k=="esc"||strings.EqualFold(k,"n"){return false} } }
func editText(label, value string) (string,bool) {
	settingsEditing=true;defer func(){settingsEditing=false}()
	runes:=[]rune(value);cursor:=len(runes)
	for {drawSettingsMenu(label,[]string{string(runes[:cursor])+"_"+string(runes[cursor:])},0,"Type: append  Backspace: delete  Left/Right: move  Enter: accept  Esc: cancel")
		k,err:=key();if err!=nil{return value,false}
		switch k {case "enter":return string(runes),true;case "esc":return value,false;case "left":if cursor>0{cursor--};case "right":if cursor<len(runes){cursor++};case "backspace":if cursor>0{runes=append(runes[:cursor-1],runes[cursor:]...);cursor--};default:rr:=[]rune(k);if len(rr)==1&&rr[0]>=32&&rr[0]<=126{runes=append(runes,0);copy(runes[cursor+1:],runes[cursor:]);runes[cursor]=rr[0];cursor++}}
	}
}
func nextInterface(current string) string {names:=[]string{"auto"};if entries,e:=os.ReadDir("/sys/class/net");e==nil{for _,v:=range entries{if v.Name()!="lo"{names=append(names,v.Name())}}};for i,n:=range names{if n==current{return names[(i+1)%len(names)]}};return names[0]}
func networkInterface(configured string) string {if configured==""{return "auto"};return configured}
func interfaceMAC(configured string) string {name:=configured;if name==""||name=="auto"{name="";if es,e:=os.ReadDir("/sys/class/net");e==nil{for _,v:=range es{if v.Name()!="lo"{name=v.Name();break}}}};if name==""{return "unavailable"};v:=readText(filepath.Join("/sys/class/net",name,"address"));if v==""{return "unavailable"};return strings.ToLower(v)}
func nextDefault(current string, items []Entry) string {choices:=[]string{"none"};for _,v:=range items{if v.Kind!="none"{choices=append(choices,v.Title)}};for i,v:=range choices{if strings.EqualFold(v,current){return choices[(i+1)%len(choices)]}};if len(choices)>1{return choices[1]};return "none"}
func defaultLabel(v string) string {if v==""{return "none (automatic)"};return v}
func settingsMachineInfo(items []Entry) {macs:=[]string{};if es,e:=os.ReadDir("/sys/class/net");e==nil{for _,v:=range es{if v.Name()!="lo"{macs=append(macs,v.Name()+": "+interfaceMAC(v.Name()))}}}
	cpu:="";cores:=0;if f,e:=os.Open("/proc/cpuinfo");e==nil{sc:=bufio.NewScanner(f);for sc.Scan(){line:=sc.Text();if strings.HasPrefix(line,"model name"){if cpu==""{_,cpu,_=strings.Cut(line,":");cpu=strings.TrimSpace(cpu)}};if strings.HasPrefix(line,"processor"){cores++}};_=f.Close()}
	mem:="unknown";if f,e:=os.Open("/proc/meminfo");e==nil{sc:=bufio.NewScanner(f);for sc.Scan(){if strings.HasPrefix(sc.Text(),"MemTotal:"){mem=strings.TrimSpace(strings.TrimPrefix(sc.Text(),"MemTotal:"));break}};_=f.Close()}
	machineUUID:=readText("/sys/class/dmi/id/product_uuid");if machineUUID==""{machineUUID=readText("/sys/class/dmi/id/product_serial")};if machineUUID==""&&len(macs)>0{machineUUID=strings.SplitN(macs[0],": ",2)[1]};uptime:=strings.Fields(readText("/proc/uptime"));booted:="unknown";if len(uptime)>0{if seconds,er:=strconv.ParseFloat(uptime[0],64);er==nil{booted=time.Now().UTC().Add(-time.Duration(seconds*float64(time.Second))).Format(time.RFC3339)}}
	lines:=[]string{"Machine UUID: "+machineUUID,"Hostname: "+readText("/proc/sys/kernel/hostname"),fmt.Sprintf("CPU: %s (%d cores)",cpu,cores),"Memory: "+mem,"Booted at: "+booted}
	disks:=[]string{};if ds,e:=os.ReadDir("/sys/class/block");e==nil{for _,d:=range ds{raw:=readText(filepath.Join("/sys/class/block",d.Name(),"size"));if n,er:=strconv.ParseUint(raw,10,64);er==nil{disks=append(disks,fmt.Sprintf("%s: %.1f GB",d.Name(),float64(n)*512/1e9))}}}
	lines=append(lines,"Disks: "+strings.Join(disks,", "));lines=append(lines,"MACs: "+strings.Join(macs,"; "));titles:=[]string{};for _,v:=range items{if v.Title!=""{titles=append(titles,v.Title)}};lines=append(lines,"Detected OSes: "+strings.Join(titles,", "))
	for i:=0;i<len(lines);i+=4{end:=i+4;if end>len(lines){end=len(lines)};drawSettingsMenu("Machine info",lines[i:end],-1,"Enter/Esc: close");k,_:=key();if k=="esc"||k=="enter"{return}}
}

func keyTimeout(d time.Duration) (string, bool, error) {
	fd := int(os.Stdin.Fd())
	if fd < 0 || fd >= 1024 { return "", false, errors.New("stdin descriptor is outside select range") }
	var old syscall.Termios
	_, _, errno := syscall.Syscall(syscall.SYS_IOCTL, uintptr(fd), uintptr(syscall.TCGETS), uintptr(unsafe.Pointer(&old)))
	if errno != 0 { return "", false, errno }
	raw := old
	raw.Lflag &^= syscall.ICANON | syscall.ECHO
	raw.Cc[syscall.VMIN] = 1
	_, _, errno = syscall.Syscall(syscall.SYS_IOCTL, uintptr(fd), uintptr(syscall.TCSETS), uintptr(unsafe.Pointer(&raw)))
	if errno != 0 { return "", false, errno }
	defer syscall.Syscall(syscall.SYS_IOCTL, uintptr(fd), uintptr(syscall.TCSETS), uintptr(unsafe.Pointer(&old)))
	if stdin.Buffered() > 0 { k, err := key(); return k, true, err }
	var set syscall.FdSet
	set.Bits[fd/64] |= int64(1) << uint(fd%64)
	tv := syscall.NsecToTimeval(d.Nanoseconds())
	n, err := syscall.Select(fd+1, &set, nil, nil, &tv)
	if err != nil { return "", false, err }
	if n == 0 { return "", false, nil }
	k, err := key()
	return k, true, err
}
