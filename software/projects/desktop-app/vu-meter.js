//
//  Created by Jay Coggin on 5/15/25.
//  Copyright © 2025 Cantaloupe Radio LLC. All rights reserved.
//

class StereoMeter {
    constructor(parentElement, backgroundImageUrl, labelText = '') {
        this.root = document.createElement('div');
        this.root.classList.add('stereo-meter');
    
        // Meter body: background + VU bars
        this.meterBody = document.createElement('div');
        this.meterBody.classList.add('meter-body');
        this.meterBody.style.backgroundImage = `url('${backgroundImageUrl}')`;
    
        // Create VU bars
        this.leftBar = document.createElement('div');
        this.rightBar = document.createElement('div');
        this.leftBar.classList.add('vu-bar', 'left');
        this.rightBar.classList.add('vu-bar', 'right');

        // Set initial scale to 0
        this.leftBar.style.transform = 'scaleY(0)';
        this.rightBar.style.transform = 'scaleY(0)';
    
        this.meterBody.appendChild(this.leftBar);
        this.meterBody.appendChild(this.rightBar);
    
        // Label
        this.label = document.createElement('div');
        this.label.classList.add('vu-label');
        this.label.textContent = labelText;
    
        // Compose
        this.root.appendChild(this.meterBody);
        this.root.appendChild(this.label);
        parentElement.appendChild(this.root);
    }
  
    updateLevels(left, right) {
      this.leftBar.style.transform = `scaleY(${Math.min(left, 1)})`;
      this.rightBar.style.transform = `scaleY(${Math.min(right, 1)})`;
    }
  }