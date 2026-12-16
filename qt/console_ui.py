"""Qt translation of MacConsoleView, MapPanelStyle and the PlaceKit map controls."""
import sys
from PySide6 import QtCore as C, QtGui as G, QtWidgets as W
from appearance import Destination, DeviceRow, Dropdown, ElidingLabel, ModeCard, Segments, Switch, Symbol, icon, label
from dialogs import datum_picker
from mapview import MapView


def button(text,handler,symbol=None):
    w=W.QPushButton(text)
    w.setCursor(C.Qt.PointingHandCursor)
    w.clicked.connect(handler)
    if symbol: w.setIcon(icon(symbol))
    return w


def column(widget,margin,spacing):
    box=W.QVBoxLayout(widget)
    box.setContentsMargins(margin,margin,margin,margin)
    box.setSpacing(spacing)
    return box


def group(parent,title):
    frame=W.QFrame()
    frame.setObjectName('panel')
    box=column(frame,16,10)
    heading=label(title,'panelTitle')
    box.addWidget(heading)
    parent.addWidget(frame)
    return frame,box,heading


class LocationGuide(W.QFrame):
    """覆盖在地图左上角；缩小再平滑放大卡片下方的瓦片，使文字及图标保持清晰。"""
    def __init__(self, map_view):
        super().__init__(map_view)
        self.setObjectName('mapGuide')
        self.setAttribute(C.Qt.WA_NoMousePropagation)
        self.setSizePolicy(W.QSizePolicy.Preferred,W.QSizePolicy.Maximum)
        self.setMaximumWidth(240)
        self.backdrop=G.QImage()
        box=column(self,12,6)
        self.heading=W.QToolButton()
        self.heading.setObjectName('guideHeading')
        self.heading.setText('定位操作指引')
        self.heading.setToolButtonStyle(C.Qt.ToolButtonTextBesideIcon)
        self.heading.setCheckable(True)
        self.heading.setChecked(True)
        self.heading.setArrowType(C.Qt.UpArrow)
        self.heading.setSizePolicy(W.QSizePolicy.Expanding,W.QSizePolicy.Preferred)
        box.addWidget(self.heading)
        content=W.QWidget()
        rows=column(content,0,6)
        box.addWidget(content)
        self.heading.toggled.connect(content.setVisible)
        self.heading.toggled.connect(lambda on:self.heading.setArrowType(C.Qt.UpArrow if on else C.Qt.DownArrow))
        self.steps=[]
        for symbol in ('phone','location','map','arrow','refresh'):
            row=W.QHBoxLayout()
            row.addWidget(Symbol(symbol,17))
            caption=label('','',True)
            row.addWidget(caption,1)
            if len(self.steps)==4:
                divider=W.QFrame()
                divider.setFrameShape(W.QFrame.HLine)
                rows.addWidget(divider)
            rows.addLayout(row)
            self.steps.append(caption)
        self.configure()

    def sizeHint(self):
        size=super().sizeHint()
        size.setWidth(self.maximumWidth())
        return size

    def sample_backdrop(self, surface):
        """从已绘制的地图底图截取卡片区域，不抓取窗口，也不触发新的重绘。"""
        area=self.geometry().intersected(surface.rect())
        if area.isEmpty():
            self.backdrop=G.QImage()
            return
        self.backdrop=surface.copy(area).scaled(max(1,area.width()//12),max(1,area.height()//12),
                                                C.Qt.IgnoreAspectRatio,C.Qt.SmoothTransformation)

    def paintEvent(self,event):
        painter=G.QPainter(self)
        painter.setRenderHint(G.QPainter.Antialiasing)
        painter.setRenderHint(G.QPainter.SmoothPixmapTransform)
        rect=C.QRectF(self.rect()).adjusted(0.5,0.5,-0.5,-0.5)
        shape=G.QPainterPath()
        shape.addRoundedRect(rect,14,14)
        painter.setClipPath(shape)
        if not self.backdrop.isNull():
            painter.drawImage(rect,self.backdrop,C.QRectF(self.backdrop.rect()))
        dark=self.palette().color(G.QPalette.Window).lightness()<128
        painter.fillPath(shape,G.QColor(32,35,48,205) if dark else G.QColor(250,250,255,202))
        painter.setClipping(False)
        painter.setPen(G.QColor(255,255,255,50) if dark else G.QColor(30,34,55,42))
        painter.drawPath(shape)

    def configure(self, app_marker=False):
        rows=('第 1 步  选择 / 连接设备',
              '第 2 步  无需关闭手机定位' if app_marker else '第 2 步  关闭手机定位',
              '第 3 步  选择需要定位的地点',
              '第 4 步  发送位置' if app_marker else '第 4 步  发送位置后，重新打开手机定位',
              '清除标记  ·  点击「清除蓝牙位置」' if app_marker else '恢复定位  ·  点击「恢复原始定位」')
        for widget, text in zip(self.steps,rows):
            if widget.text()!=text: widget.setText(text)


class JitterSettings(W.QWidget):
    """桌面和 Android 分别保存抖动开关及米制半径，默认关闭，下次发送时采用。"""
    def __init__(self, settings):
        super().__init__()
        box=column(self,0,10)
        self.toggle=Switch('精度随机抖动')
        self.toggle.setMinimumHeight(24)
        self.toggle.setMinimumWidth(self.toggle.fontMetrics().horizontalAdvance(self.toggle.text())+44)
        self.toggle.setChecked(settings.value('iap2/jitterEnabled',False,type=bool))
        self.radius=W.QDoubleSpinBox()
        self.radius.setDecimals(2)
        self.radius.setRange(0,20_015_114)
        self.radius.setSingleStep(0.5)
        self.radius.setSuffix(' m')
        self.radius.setAccessibleName('随机抖动半径（米）')
        radius=settings.value('iap2/jitterRadiusMeters',2.0,type=float)
        self.radius.setValue(radius if 0 <= radius <= self.radius.maximum() else 2.0)
        self.radius.setEnabled(self.toggle.isChecked())
        self.toggle.toggled.connect(self.radius.setEnabled)
        self.toggle.toggled.connect(lambda on:settings.setValue('iap2/jitterEnabled',on))
        self.radius.valueChanged.connect(lambda v:settings.setValue('iap2/jitterRadiusMeters',v))
        box.addWidget(self.toggle)
        row=W.QHBoxLayout()
        box.addLayout(row)
        row.addWidget(label('抖动半径'))
        row.addStretch()
        row.addWidget(self.radius)
        self.setToolTip('下次发送位置时生效；关闭后发送原选点。')


def chooser(d):
    page=W.QWidget()
    page.setObjectName('chooser')
    outer=column(page,30,0)
    content=W.QWidget()
    content.setMaximumWidth(738)
    content.setSizePolicy(W.QSizePolicy.Expanding,W.QSizePolicy.Preferred)
    box=column(content,0,28)
    box.addWidget(label('选择定位模式','chooserTitle'))
    row=W.QHBoxLayout()
    row.setSpacing(18)
    for mode,title,detail in [('classic','蓝牙模式','连接 iAP2 配件会话或手机 Everywhere App'),
                              ('software','软件模拟模式','自动识别 USB 和 Wi-Fi 设备')]:
        card=ModeCard(title,detail,mode=='classic')
        card.clicked.connect(lambda checked=False,m=mode:d.enter(m))
        row.addWidget(card,1)
    box.addLayout(row)
    outer.addStretch()
    center=W.QHBoxLayout()
    center.addStretch(); center.addWidget(content,100); center.addStretch()
    # Keep the selector centered with its Swift maximum width at every window size.
    outer.addLayout(center)
    outer.addStretch()
    return page


def segment(parent,items):
    frame=W.QFrame()
    frame.setObjectName('segments')
    box=column(frame,3,0)
    bar=Segments(items)
    box.addWidget(bar)
    parent.addWidget(frame)
    return bar


def install_map_guide(map_view):
    """桌面与 Android 使用同一张指引卡，距地图上、左边缘各 12 个逻辑像素。"""
    guide=LocationGuide(map_view)
    map_view.guide_overlay=guide
    overlay=column(map_view,12,0)
    overlay.addWidget(guide,0,C.Qt.AlignLeft | C.Qt.AlignTop)
    overlay.addStretch()
    return guide


def map_area(d):
    d.map=MapView()
    d.map.picked.connect(lambda a,b:d.draft((a,b),False))
    d.map.favorite_picked.connect(lambda name,a,b:d.draft((a,b),name=name))
    d.guide=install_map_guide(d.map)
    for name,step in [('放大',1),('缩小',-1)]:
        action=d.map.addAction(name)
        action.setShortcut('+' if step>0 else '-')
        action.triggered.connect(lambda checked=False,n=step:d.map.zoom(n))
    refresh=d.map.addAction('刷新当前地图')
    refresh.setShortcuts(G.QKeySequence.StandardKey.Refresh)
    refresh.triggered.connect(d.map.refresh_tiles)
    d.map.setContextMenuPolicy(C.Qt.ActionsContextMenu)
    return d.map


def place_page(d,page):
    tools=W.QFrame()
    tools.setObjectName('mapTools')
    page.addWidget(tools)
    row=W.QHBoxLayout(tools)
    row.setContentsMargins(9,4,6,4); row.setSpacing(2)
    search=button('搜索地点或地址',lambda:d.places('search'),'search')
    search.setObjectName('searchPill')
    row.addWidget(search,1)
    divider=W.QFrame(); divider.setFixedSize(1,22); divider.setObjectName('separator')
    row.addWidget(divider)
    layers=button('',lambda:d.layers(layers),'layers')
    layers.setObjectName('mapIcon')
    layers.setAccessibleName('地图图层'); layers.setToolTip('地图图层')
    row.addWidget(layers)
    dest=Destination()
    dest.setObjectName('destination')
    card=column(dest,18,8)
    top=W.QHBoxLayout()
    top.addWidget(Symbol('location',14,'white')); top.addWidget(label('目的地'))
    top.addStretch()
    d.save=button('收藏',d.save_place)
    d.save.setObjectName('save')
    top.addWidget(d.save)
    card.addLayout(top)
    d.place_title=ElidingLabel('destinationTitle')
    d.place_coord=label('点按地图，或搜索地点名称')
    card.addWidget(d.place_title); card.addWidget(d.place_coord)
    page.addWidget(dest)
    shortcuts=W.QHBoxLayout(); shortcuts.setSpacing(9)
    d.shortcuts={}
    for key,title,symbol in [('favorites','收藏','bookmark'),('recent','最近使用','clock')]:
        w=button('',lambda checked=False,k=key:d.places(k))
        w.setMinimumHeight(56)
        w.setAccessibleName(title)
        layout=W.QHBoxLayout(w); layout.setContentsMargins(10,8,8,8)
        layout.addWidget(Symbol(symbol,22,'#6b60c7' if key=='favorites' else '#ee9736'))
        info=W.QVBoxLayout(); info.setSpacing(2)
        info.addWidget(label(title,'panelTitle'))
        detail=ElidingLabel('caption')
        info.addWidget(detail); layout.addLayout(info,1)
        d.shortcuts[key]=detail
        shortcuts.addWidget(w,1)
    page.addLayout(shortcuts)
    _,box,_=group(page,'坐标 · WGS 84')
    d.place_datum=datum_picker('选点底图')
    box.addWidget(d.place_datum)
    fields=W.QHBoxLayout()
    for attr,title in [('lat','纬度'),('lon','经度')]:
        v=W.QVBoxLayout(); v.setSpacing(3)
        v.addWidget(label(title,'caption'))
        field=W.QLineEdit()
        field.setAccessibleName(title)
        field.setPlaceholderText(title)
        setattr(d,attr,field)
        v.addWidget(field); fields.addLayout(v,1)
    box.addLayout(fields)
    d.view_point=button('在地图上查看草稿',d.show_entry)
    box.addWidget(d.view_point)


def device_page(d,page):
    machine='Mac' if sys.platform=='darwin' else '电脑'
    d.bt_group,box,_=group(page,'蓝牙连接方式')
    d.roles=segment(box,[('iAP2','radio','classic'),('扫手机','phone','central'),('扫'+machine,'laptop','reverse')])
    d.role_hint=label('','muted',True); box.addWidget(d.role_hint)
    _,box,d.device_title=group(page,'目标设备')
    d.device_controls=W.QWidget()
    box.addWidget(d.device_controls)
    d.pairing_box=W.QWidget()
    pairing=column(d.pairing_box,0,10)
    pairing.addWidget(label('解锁 iPhone，打开「设置 → 蓝牙」并停留在该页面。','muted',True))
    d.pairing_status=label('','caption',True)
    pairing.addWidget(d.pairing_status)
    d.nearby=W.QListWidget()
    d.nearby.setAccessibleName('附近的经典蓝牙设备')
    d.nearby.setMaximumHeight(155)
    d.nearby.itemClicked.connect(d.pair_nearby)
    d.nearby.itemActivated.connect(d.pair_nearby)
    pairing.addWidget(d.nearby)
    tools=W.QHBoxLayout()
    d.retry_pair=button('重新搜索',d.discover_phone,'refresh')
    tools.addWidget(d.retry_pair); tools.addStretch()
    tools.addWidget(button('返回',d.close_pairing))
    pairing.addLayout(tools)
    box.addWidget(d.pairing_box)
    d.advanced=button('高级连接设置',lambda:d.transport_group.setVisible(d.advanced.isChecked()),'down')
    d.advanced.setObjectName('disclosure'); d.advanced.setCheckable(True)
    page.addWidget(d.advanced)
    d.transport_group,transport_box,_=group(page,'执行后端')
    d.transport=Dropdown('连接方式','cable')
    for title,key in [('自动 · 优先 USB','auto'),('仅 USB','USB'),('仅 Wi-Fi','Network')]: d.transport.addItem(title,key)
    transport_box.addWidget(d.transport)
    transport_box.addWidget(label('同一设备有两种连接时优先使用 USB。','caption',True))
    box=column(d.device_controls,0,10)
    d.pair=button('',d.discover_phone)
    d.pair.setAccessibleName('连接新 iPhone')
    d.pair.setObjectName('deviceCard')
    d.pair.setMinimumHeight(58)
    row=W.QHBoxLayout(d.pair); row.setContentsMargins(10,10,10,10)
    row.addWidget(Symbol('phone',32,'white',True))
    words=W.QVBoxLayout(); words.setSpacing(2)
    words.addWidget(label('连接新 iPhone','panelTitle'))
    words.addWidget(label('搜索附近设备并验证 iAP2 配件身份','caption',True))
    row.addLayout(words,1); row.addWidget(Symbol('next',12))
    box.addWidget(d.pair)
    select=W.QHBoxLayout()
    d.devices=Dropdown('已有iPhone连接','phone')
    select.addWidget(d.devices,1)
    d.refresh=button('刷新',d.scan,'refresh')
    d.refresh.setAccessibleName('刷新设备')
    select.addWidget(d.refresh)
    d.software_devices=W.QListWidget()
    d.software_devices.setObjectName('softwareDevices')
    d.software_devices.setItemDelegate(DeviceRow(d.software_devices))
    d.software_devices.setAccessibleName('可用 USB 和 Wi-Fi 设备')
    d.software_devices.setHorizontalScrollBarPolicy(C.Qt.ScrollBarAlwaysOff)
    d.software_devices.setMinimumHeight(64)
    d.software_devices.setMaximumHeight(170)
    d.software_devices.currentRowChanged.connect(d.devices.setCurrentIndex)
    box.addWidget(d.software_devices)
    d.no_devices=label('未发现设备。连接并解锁 iPhone 后可刷新列表。','caption',True)
    box.addWidget(d.no_devices)
    box.addLayout(select)
    d.refresh_result=label('','caption',True); box.addWidget(d.refresh_result)
    d.auth=button('认证程序',d.controls,'down')
    d.auth.setObjectName('disclosure'); d.auth.setCheckable(True); box.addWidget(d.auth)
    d.auth_box=W.QWidget()
    auth=column(d.auth_box,2,6)
    d.provider=label('','caption',True)
    auth.addWidget(d.provider)
    auth.addWidget(button('选择外部程序…',d.choose_provider))
    d.reset_provider=button('使用内置程序',lambda:d.set_provider(''))
    auth.addWidget(d.reset_provider)
    box.addWidget(d.auth_box)
    d.wifi_address=button('通过 Wi-Fi IP 验证设备',d.select_wifi_address)
    d.prepare=button('信任设备并启用 Wi-Fi',d.prepare_wifi)
    d.code=W.QLineEdit()
    d.code.setPlaceholderText('手机显示的六位蓝牙接收码')
    d.code.setMaxLength(6); d.code.setEchoMode(W.QLineEdit.Password)
    d.ble_connect=button('连接手机',d.connect_selected)
    d.device_stop=button('断开蓝牙',d.stop_bt)
    for w in [d.wifi_address,d.prepare,d.ble_connect,d.device_stop,d.code]: box.addWidget(w)
    d.remote_group,remote,_=group(page,'手机遥控')
    remote.addWidget(label('网络遥控 · 局域网与公网','panelTitle'))
    ports=W.QHBoxLayout(); ports.addWidget(label('TCP 监听端口')); ports.addStretch()
    d.remote_port=W.QLineEdit(str(d.settings.value('port',49372)))
    d.remote_port.setAccessibleName('TCP 监听端口')
    d.remote_port.setValidator(G.QIntValidator(1,65535,d.remote_port))
    d.remote_port.setMaximumWidth(92)
    ports.addWidget(d.remote_port); remote.addLayout(ports)
    d.bonjour=Switch('通过 Bonjour 在局域网发现')
    d.bonjour.setMinimumHeight(24)
    d.bonjour.setChecked(d.settings.value('remote/bonjour',True,type=bool))
    d.bonjour.toggled.connect(lambda on:d.settings.setValue('remote/bonjour',on))
    remote.addWidget(d.bonjour)
    d.remote_network=button('开启网络遥控',lambda:d.remote_action('network'),'wifi')
    remote.addWidget(d.remote_network)
    remote.addWidget(label('USB 手机连接','panelTitle'))
    d.remote_usb=button('连接 USB 手机',lambda:d.remote_action('usb'),'cable')
    remote.addWidget(d.remote_usb)
    actions=W.QHBoxLayout()
    d.reveal=button('显示配对码',d.controls)
    d.reveal.setCheckable(True)
    actions.addWidget(d.reveal)
    actions.addWidget(button('撤销配对',lambda:d.remote_action('revoke')))
    remote.addLayout(actions)
    d.remote_code=label('','',True)
    d.remote_code.setTextInteractionFlags(C.Qt.TextSelectableByMouse)
    remote.addWidget(d.remote_code)
    d.remote_stop=button('停止遥控',lambda:d.remote_action('stop'))
    remote.addWidget(d.remote_stop)


def workspace(d):
    body=W.QSplitter(C.Qt.Horizontal)
    body.setHandleWidth(1)
    map_widget=map_area(d)
    panel=W.QWidget()
    panel.setObjectName('inspector')
    panel.setMinimumWidth(350); panel.setMaximumWidth(470)
    side=column(panel,0,0)
    header=W.QWidget()
    header_box=column(header,16,12)
    head=W.QHBoxLayout()
    head.addWidget(Symbol('location',32,'white',True))
    d.title=label('','heading')
    head.addWidget(d.title); head.addStretch()
    d.back=button('切换模式',d.leave); head.addWidget(d.back)
    header_box.addLayout(head)
    nav=segment(header_box,[('地点','map','place'),('设备','device','devices'),('会话','wave','session')])
    side.addWidget(header)
    d.tabs=W.QStackedWidget()
    side.addWidget(d.tabs,1)
    nav.currentChanged.connect(d.tabs.setCurrentIndex)
    d.tabs.currentChanged.connect(nav.setCurrentIndex)
    pages=[]
    for _ in range(3):
        scroll=W.QScrollArea(); scroll.setFrameShape(W.QFrame.NoFrame); scroll.setWidgetResizable(True)
        scroll.setHorizontalScrollBarPolicy(C.Qt.ScrollBarAlwaysOff)
        widget=W.QWidget(); widget.setObjectName('page')
        box=column(widget,16,14); box.setContentsMargins(16,0,16,12)
        box.setAlignment(C.Qt.AlignTop)
        scroll.setWidget(widget)
        widget.setAutoFillBackground(False); scroll.viewport().setAutoFillBackground(False)
        d.tabs.addWidget(scroll); pages.append(box)
    place_page(d,pages[0]); device_page(d,pages[1])
    d.session_summary,session,_=group(pages[2],'会话状态')
    d.session_target=label('尚未选定设备。','panelTitle',True)
    session.addWidget(d.session_target)
    for name,value in [('独立真机定位','未确认'),('实际位置恢复','未确认'),('其他 App 的位置','未观察')]:
        row=W.QHBoxLayout(); row.addWidget(label(name)); row.addStretch(); row.addWidget(label(value,'caption'))
        session.addLayout(row)
    _,history,_=group(pages[2],'会话回执')
    d.logview=W.QPlainTextEdit(); d.logview.setReadOnly(True); d.logview.document().setMaximumBlockCount(100)
    history.addWidget(d.logview)
    footer=W.QFrame(); footer.setObjectName('footer')
    command=column(footer,14,8)
    d.target_row=W.QWidget(); targets=W.QHBoxLayout(d.target_row); targets.setContentsMargins(0,0,0,0)
    meta=W.QVBoxLayout(); meta.setSpacing(2)
    meta.addWidget(label('命令目标','caption'))
    d.target_name=ElidingLabel()
    d.target_name.setSizePolicy(W.QSizePolicy.Ignored,W.QSizePolicy.Preferred)
    meta.addWidget(d.target_name); targets.addLayout(meta,1)
    targets.addWidget(button('选择设备',lambda:d.tabs.setCurrentIndex(1)))
    command.addWidget(d.target_row)
    d.status=label('请选择设备','',True)
    command.addWidget(d.status)
    d.jitter=JitterSettings(d.settings)
    command.addWidget(d.jitter)
    actions=W.QHBoxLayout()
    d.apply=button('发送地图选点',lambda:d.send('set'))
    d.apply.setObjectName('primary'); d.apply.setIcon(icon('location','white'))
    d.clear=button('恢复原始定位',lambda:d.send('clear'))
    d.clear.setObjectName('secondary')
    for w in (d.apply,d.clear): actions.addWidget(w,1)
    command.addLayout(actions)
    outer=W.QHBoxLayout(); outer.setContentsMargins(12,0,12,12); outer.addWidget(footer); side.addLayout(outer)
    body.addWidget(map_widget); body.addWidget(panel); body.setChildrenCollapsible(False)
    body.setStretchFactor(0,1); body.setStretchFactor(1,0); body.setSizes([730,390])
    return body
