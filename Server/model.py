"""EfficientNet-B0 probability pooling and EfficientNet-B0 + GRU."""
import torch
from torch import nn
from torch.nn.utils.rnn import pack_sequence
from torchvision.models import EfficientNet_B0_Weights, efficientnet_b0

WEIGHTS = EfficientNet_B0_Weights.IMAGENET1K_V1

class EfficientNet(nn.Module):
    def __init__(self, frames=4, pretrained=True, fine_tune=False):
        super().__init__()
        network = efficientnet_b0(weights=WEIGHTS if pretrained else None)
        self.features, self.avgpool = network.features, network.avgpool
        self.classifier = nn.Sequential(nn.Dropout(0.2), nn.Linear(1280, 3))
        self.frames = frames
        self.set_fine_tune(fine_tune)

    def set_fine_tune(self, enabled=True):
        self.fine_tune = bool(enabled)
        self.features.requires_grad_(False)
        if self.fine_tune:
            self.features[6:].requires_grad_(True)
        self.train(self.training)
        return self

    # tránh cập nhật các tham số của các lớp BatchNorm và các lớp không finetuning
    def train(self, mode=True):
        super().train(mode) 
        for block in self.features[:6 if self.fine_tune else 9]:
            block.eval()  # Freeze BatchNorm buffers and stochastic depth as well.
        return self
    # chỉ lấy frame không bị lỗi
    def _encode(self, video, mask):
        if video.ndim != 5 or video.shape[2:] != (3, 224, 224):
            raise ValueError("video must have shape [B,T,3,224,224]")
        if not video.is_floating_point() or min(video.shape[:2]) < 1:
            raise ValueError("video must be floating point with nonempty B and T")
        if self.frames is not None and video.shape[1] != self.frames:
            raise ValueError(f"Expected {self.frames} frames per clip")
        if mask is None:
            mask = torch.ones(video.shape[:2], dtype=torch.bool, device=video.device)
        if mask.shape != video.shape[:2] or mask.dtype != torch.bool:
            raise ValueError("mask must be boolean [B,T]")
        mask = mask.to(video.device)
        if mask.any():
            features = self.avgpool(self.features(video[mask])).flatten(1) # làm phẳng ma trận Batch x Frame x Feature
        else:
            features = video.new_empty((0, 1280))
        return features, mask

    # output ma trận batch x label, valid là ma trận batch x 1 thể hiện cụm frame dự đoán hợp lệ
    def forward(self, video, mask=None, *, log_probs=False):

        features, mask = self._encode(video, mask) # trả về ma trận BatchxFrame,Feature = 1280
        valid = mask.any(1)
        output = video.new_zeros((len(video), 3), dtype=torch.float32) # ma trận Batch x Label  = 0
        if valid.any():
            scores = output.new_full((*mask.shape, 3), -torch.inf)
            scores[mask] = self.classifier(features).float().log_softmax(-1) # 2 x Frame x Label
            pooled = scores[valid].logsumexp(1) - mask[valid].sum(1).float().log()[:, None]
            output[valid] = pooled if log_probs else pooled.exp()
        return output, valid
    # để tách lr ở 2 layer khác nhau
    def parameter_groups(self, lr_head, lr_backbone=None):
        head, encoder = [], []
        for name, parameter in self.named_parameters():
            if parameter.requires_grad:
                (encoder if name.startswith("features.") else head).append(parameter)
        groups = [dict(name="head", params=head, lr=lr_head)]
        if encoder:
            if lr_backbone is None:
                raise ValueError("Fine-tuning requires lr_backbone")
            groups.append(dict(name="encoder", params=encoder, lr=lr_backbone))
        return groups

    def forward_features(self, video, mask=None):
        """1280-D mean feature, before the existing probability-pooling head."""
        features, mask = self._encode(video, mask)
        output = video.new_zeros((*mask.shape, 1280))
        output[mask] = features.to(output.dtype)
        return output.sum(1) / mask.sum(1).clamp_min(1)[:, None], mask.any(1)


class EfficientNetGRU(EfficientNet):
    def __init__(self, pretrained=True, fine_tune=True, hidden_size=128):
        super().__init__(frames=4, pretrained=pretrained, fine_tune=fine_tune)
        self.frames = None
        self.gru = nn.GRU(1280, hidden_size, num_layers=1, batch_first=True)
        self.classifier = nn.Sequential(nn.Dropout(0.2), nn.Linear(hidden_size, 3))
        self.train(self.training)

    def forward_features(self, video, mask=None):
        features, mask = self._encode(video, mask)
        lengths = mask.sum(1) # tính số frame hợp lệ cho mỗi video trong batch
        valid = lengths > 0 #[True, False, True, ...] thể hiện các frame hợp lệ
        output = video.new_zeros((len(video), self.gru.hidden_size))
        if valid.any():
            sequences = features.split(lengths[valid].tolist()) # chia ma trận features thành các chuỗi frame hợp lệ theo từng video
            packed = pack_sequence(list(sequences), enforce_sorted=False)
            _, hidden = self.gru(packed) 
            output[valid] = hidden[-1].to(output.dtype)
        return output, valid

    def forward(self, video, mask=None, *, log_probs=False):
        features, valid = self.forward_features(video, mask)
        output = video.new_zeros((len(video), 3), dtype=torch.float32)
        if valid.any():
            scores = self.classifier(features[valid]).float().log_softmax(-1)
            output[valid] = scores if log_probs else scores.exp()
        return output, valid


class AudioMobileNetV2(nn.Module):
    """PANNs-compatible MobileNetV2; no ImageNet weights or RGB resizing.

    Architecture: https://github.com/qiuqiangkong/audioset_tagging_cnn
    Uses torchvision residual modules with PANNs' average-pool downsampling.
    """
    modality = "audio"
    checkpoint_url = "https://zenodo.org/records/3987831/files/MobileNetV2_mAP%3D0.383.pth?download=1"
    checkpoint_md5 = "838421a9262cce976aa247946d6e2983"

    def __init__(self, pretrained=True, checkpoint=None):
        from torchvision.models import mobilenet_v2
        from torchaudio.transforms import MelSpectrogram, TimeMasking, FrequencyMasking
        super().__init__()
        self.mel = MelSpectrogram(sample_rate=32000, n_fft=1024, win_length=1024, hop_length=320,
                                 f_min=50, f_max=14000, n_mels=64, power=2, center=True,
                                 pad_mode="reflect", norm="slaney", mel_scale="slaney")
        self.spec_augment = nn.Sequential(TimeMasking(8, iid_masks=True), FrequencyMasking(4, iid_masks=True))
        self.bn0 = nn.BatchNorm2d(64)
        self.features = mobilenet_v2(weights=None).features
        self.features[0] = nn.Sequential(nn.Conv2d(1, 32, 3, padding=1, bias=False), nn.AvgPool2d(2),
                                         nn.BatchNorm2d(32), nn.ReLU6(inplace=True))
        for i, block in enumerate(self.features[1:-1], 1):
            layers = []
            for layer in block.conv:
                for item in list(layer.children()) if isinstance(layer, nn.Sequential) else [layer]:
                    layers.append(item)
                    if isinstance(item, nn.Conv2d) and item.groups == item.in_channels:
                        stride = 2 if i == 11 else 1 if i == 14 else item.stride[0]
                        item.stride = (1, 1)
                        layers.append(nn.AvgPool2d(stride))
            block.conv = nn.Sequential(*layers)
        self.fc1 = nn.Linear(1280, 1024)
        self.classifier = nn.Sequential(nn.Dropout(.5), nn.Linear(1024, 3))
        if pretrained:
            import hashlib
            from pathlib import Path
            path = Path(checkpoint) if checkpoint else Path(torch.hub.get_dir()) / "checkpoints" / "MobileNetV2_mAP=0.383.pth"
            path.parent.mkdir(parents=True, exist_ok=True)
            if not path.exists():
                torch.hub.download_url_to_file(self.checkpoint_url, str(path))
            if hashlib.md5(path.read_bytes()).hexdigest() != self.checkpoint_md5:
                raise ValueError(f"PANNs checkpoint checksum mismatch: {path}")
            state = torch.load(path, map_location="cpu", weights_only=False)["model"]
            for name in ("features", "bn0", "fc1"):
                getattr(self, name).load_state_dict({k[len(name)+1:]: v for k, v in state.items() if k.startswith(name+".")})
            self.mel.mel_scale.fb.copy_(state["logmel_extractor.melW"])
        self.set_fine_tune(True)

    def set_fine_tune(self, enabled=True):
        self.fine_tune = bool(enabled)
        self.features.requires_grad_(False)
        self.bn0.requires_grad_(False)
        self.fc1.requires_grad_(self.fine_tune)
        if self.fine_tune:
            self.features[14:19].requires_grad_(True)
        self.train(self.training)
        return self

    def train(self, mode=True):
        super().train(mode)
        self.bn0.eval()
        for block in self.features[:14 if self.fine_tune else 19]:
            block.eval()
        return self

    def forward_features(self, waveform, mask=None):
        if waveform.ndim != 2 or waveform.shape[1] != 64000 or not waveform.is_floating_point():
            raise ValueError("audio must be float waveform [B,64000], mono 32 kHz / 2 s")
        if mask is not None and (mask.dtype != torch.bool or mask.shape not in ((len(waveform),), (len(waveform), 1))):
            raise ValueError("audio validity must be bool [B] or [B,1], not the video frame mask")
        valid = mask.reshape(-1).to(waveform.device) if mask is not None else torch.ones(len(waveform), dtype=torch.bool, device=waveform.device)
        output = waveform.new_zeros((len(waveform), 1024))
        if valid.any():
            with torch.autocast(waveform.device.type, enabled=False):
                x = 10*torch.log10(self.mel(waveform[valid].float()).clamp_min(1e-10))
            x = self.bn0(x[:, :, :, None]).squeeze(-1)
            if self.training:
                x = self.spec_augment(x[:, None])[:, 0]
            x = x.transpose(1, 2)[:, None]
            x = self.features(x).mean(3)
            x = x.amax(2) + x.mean(2)
            output[valid] = self.fc1(x).relu().to(output.dtype)
        return output, valid

    def forward(self, waveform, mask=None, *, log_probs=False):
        features, valid = self.forward_features(waveform, mask)
        output = waveform.new_zeros((len(waveform), 3), dtype=torch.float32)
        if valid.any():
            scores = self.classifier(features[valid]).float().log_softmax(-1)
            output[valid] = scores if log_probs else scores.exp()
        return output, valid

    def parameter_groups(self, lr_head, lr_backbone=None):
        return [dict(name="head", params=self.classifier.parameters(), lr=lr_head),
                dict(name="encoder", params=[p for name, p in self.named_parameters()
                                             if not name.startswith("classifier.") and p.requires_grad], lr=lr_backbone)]


class AudioVideoFusion(nn.Module):
    """GRU and PANNs embeddings -> two 256-D projections -> one clip prediction."""
    modality = "fusion"

    def __init__(self, hidden_size=128):
        super().__init__()
        self.video = EfficientNetGRU(pretrained=False, hidden_size=hidden_size)
        self.audio = AudioMobileNetV2(pretrained=False)
        self.video.classifier = self.audio.classifier = nn.Identity()
        self.video_projection = nn.Linear(hidden_size, 256)
        self.audio_projection = nn.Linear(1024, 256)
        self.classifier = nn.Sequential(nn.Linear(512, 128), nn.ReLU(), nn.Linear(128, 3))
        self.set_fine_tune(True)

    def set_fine_tune(self, enabled=True, *, train_gru=False, train_audio=False):
        self.fine_tune = bool(enabled)
        self.train_gru = bool(enabled or train_gru)
        self.train_audio = bool(enabled or train_audio)
        self.video.set_fine_tune(enabled)
        self.video.gru.requires_grad_(self.train_gru)
        self.audio.set_fine_tune(self.train_audio)
        self.train(self.training)
        return self

    def train(self, mode=True):
        super().train(mode)
        if not self.fine_tune:
            self.video.eval()
            self.audio.train(mode and self.train_audio)
            self.video.gru.train(mode and self.train_gru)
        return self

    def forward(self, video, audio, mask=None, audio_valid=None, *, log_probs=False):
        if len(video) != len(audio):
            raise ValueError("Video and audio batch sizes must match")
        if mask is None:
            mask = torch.ones(video.shape[:2], dtype=torch.bool, device=video.device)
        if audio_valid is None:
            audio_valid = torch.ones(len(audio), dtype=torch.bool, device=audio.device)
        valid = mask.any(1) & audio_valid.reshape(-1)
        video_feature, _ = self.video.forward_features(video, mask & valid[:, None])
        audio_feature, _ = self.audio.forward_features(audio, valid)
        output = video.new_zeros((len(video), 3), dtype=torch.float32)
        if valid.any():
            combined = torch.cat((self.video_projection(video_feature[valid]),
                                  self.audio_projection(audio_feature[valid])), dim=1)
            scores = self.classifier(combined).float().log_softmax(-1)
            output[valid] = scores if log_probs else scores.exp()
        return output, valid

    def parameter_groups(self, lr_head, lr_backbone=None):
        groups = {"head": [], "encoder": []}
        for name, parameter in self.named_parameters():
            if parameter.requires_grad:
                groups["encoder" if name.startswith(("video.", "audio.")) else "head"].append(parameter)
        return [dict(name=name, params=params, lr=lr_head if name == "head" else lr_backbone)
                for name, params in groups.items() if params]
